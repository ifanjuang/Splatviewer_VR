"""Patch wiring tests. UE automation separately exercises the actual decoder."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import patch_guwinston_async as p


def fixture():
    return {
        p.HEADER:b"#pragma once\n\tbool LoadFromPly(const FString& FilePath);\n",
        p.ASSET:b"""bool UGaussianSplatAsset::BuildCompressedDataFromRuntimeData()
{
        LogCompressedAttributeStats(this, *NewCompressed, LogScales, SHDataForStats, SortedIndices);
        *GetPathName(),
}
void UGaussianSplatAsset::CacheSerializedCompressedDataFromRuntimeData()
{}
""",
        p.LOADER_H:b"static bool Load(const FString& FilePath, FGaussianSplatData& OutData);",
        p.LOADER:b"""#include "HAL/FileManager.h"
bool FGaussianSplatPlyLoader::Load(const FString& FilePath, FGaussianSplatData& OutData)
{
        if (!FFileHelper::LoadFileToArray(FileData, *FilePath))
        {}
    // Parse the PLY header
    // Validate required properties
}
""",
    }


class AsyncPatchTests(unittest.TestCase):
    def test_worker_and_original_compression_path(self):
        out=p.transform(fixture())
        self.assertIn(b"SPLATVIEWER_GUWINSTON_ASYNC_PREPARATION",out[p.HEADER])
        self.assertIn(b"LabCompress(SplatData, CompressedSplatData, this)",out[p.ASSET])
        self.assertIn(b"LabCompress(Data,Packed,nullptr)",out[p.ASSET])
        self.assertIn(b"if (Owner) LogCompressedAttributeStats",out[p.ASSET])
        self.assertIn(b"bLabBounded=false",out[p.LOADER_H])
        self.assertIn(b"512ll*1024*1024",out[p.LOADER])
        self.assertIn(b"LabValidateVertexLayout(FileData,LabEnd,LabCount,LabStride)",out[p.LOADER])
        self.assertIn(b"Header.BytesPerVertex=LabStride",out[p.LOADER])
        self.assertIn(b"C != '\\n'",out[p.LOADER])

    def test_fail_closed_before_writes(self):
        sources=fixture()
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            for rel,data in sources.items():
                target=root/rel
                target.parent.mkdir(parents=True,exist_ok=True)
                target.write_bytes(data)
            pins={rel:p.blob(data) for rel,data in sources.items()}
            changed=p.LOADER
            (root/changed).write_bytes(sources[changed]+b"\n// changed")
            with patch.object(p,"PIN",pins):
                with self.assertRaises(ValueError):
                    p.apply(root)
                for rel,data in sources.items():
                    self.assertEqual((root/rel).read_bytes(),data+(b"\n// changed" if rel==changed else b""))
                (root/changed).write_bytes(sources[changed])
                result=p.apply(root)
                self.assertEqual(len(result),4)
                with self.assertRaises(ValueError):
                    p.apply(root)
