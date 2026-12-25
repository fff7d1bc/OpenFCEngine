"""Verify the offline Metal build and the resources supplied by scene_gpu.c."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest


GPU = Path(__file__).resolve().parents[2] / "src/rendering/gpu"
FILES = ("gpu.vert", "gpu.frag", "gpu.vert.metal", "gpu.frag.metal")


class Shaders(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        for name in (*FILES, "gpu_shaders.py"):
            shutil.copyfile(GPU / name, self.folder / name)

    def embed(self, failure=None):
        header = self.folder / "gpu_shaders.h"
        header.unlink(missing_ok=True)
        result = subprocess.run(
            [sys.executable, "-B", "gpu_shaders.py", "--metal",
             "--glslc", "./absent", "--spirv-cross", "./absent", header.name],
            cwd=self.folder, capture_output=True, text=True)
        if failure:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(failure, result.stderr)
            self.assertFalse(header.exists())
            return
        self.assertEqual(result.returncode, 0, result.stderr)
        return header.read_text(encoding="ascii")

    def test_embedding(self):
        header = self.embed()
        self.assertIn("#define FC_GPU_EMBEDDED_MSL 1", header)
        for stage, name in (("vertex", FILES[2]), ("fragment", FILES[3])):
            body = header.split(f"fc_gpu_{stage}_code[] = {{", 1)[1].split("}", 1)[0]
            binary = bytes(int(byte, 16) for byte in re.findall(r"0x([0-9a-f]{2})", body))
            self.assertNotIn(b"\0", binary)
            self.assertEqual(binary, (GPU / name).read_text(encoding="utf-8").encode())
        for name in FILES:
            path = self.folder / name
            path.write_bytes(path.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
        self.assertEqual(self.embed(), header)

    def test_stale(self):
        for name in FILES:
            path = self.folder / name
            original = path.read_bytes()
            with self.subTest(name=name):
                path.write_bytes(original + b"// changed\n")
                self.embed("Stale " + name.removesuffix(".metal") + ".metal")
                path.write_bytes(original)

    def test_bindings(self):
        vs, fs = ((GPU / name).read_text(encoding="utf-8") for name in FILES[2:])
        attrs = re.findall(r"(\w+ \w+) \[\[attribute\((\d+)\)\]\]", vs)
        expected = ("float2 position", "float2 texcoord", "float3 tint", "float palette_row",
                    "float4 surface", "uint4 caster_ids", "uint4 bounds", "uint2 lights")
        self.assertEqual(attrs, [(text, str(i)) for i, text in enumerate(expected)])
        self.assertIn("float4 gl_Position [[position]]", vs)
        self.assertIn("float4 out_color [[color(0)]]", fs)
        # SDL flips the completed scene. Inverting the vertex here would flip it twice.
        self.assertNotRegex(vs, r"gl_Position\.y\s*=")
        for stage, text, binding in (("vertex", vs, [("View", "0")]),
                                     ("fragment", fs, [("Draw", "0"), ("Lighting", "1")])):
            self.assertIn(f"{stage} main0_out main0(", text)
            varyings = re.findall(r"(\w+ \w+) \[\[user\(locn(\d+)\)", text)
            self.assertEqual(varyings, [("float2 uv", "0"), ("float3 rgb", "1"), ("float row", "2"),
                                        ("float4 pos", "3"), ("int4 shadow_ids", "4"),
                                        ("int4 region", "5"), ("int light_mask", "6")])
            self.assertEqual(re.findall(r"constant (\w+)& \w+ \[\[buffer\((\d+)\)\]\]", text), binding)
        self.assertEqual(re.findall(r"texture2d<uint> (\w+) \[\[texture\((\d+)\)\]\]", fs),
                         [("indices", "0"), ("palette", "1"), ("art", "2")])
        for name in ("indices", "palette", "art"):
            self.assertIn(f"{name}.read(", fs)
        self.assertNotIn("[[sampler(", fs)
        self.assertIn("float4 casters[192]", fs)
        self.assertIn("float4 lamps[24]", fs)


if __name__ == "__main__":
    unittest.main()
