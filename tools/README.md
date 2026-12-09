# HALTZ host tools

Python tools that run on the PC (serial monitors, protocol sniffers, code generators that read
`shared/haltz_proto/include/haltz/msg_ids.def`).

| Tool | What it does |
|---|---|
| `hzasm.py` | Assembler for the HALTZ VM (`docs/vm-v1.md` section 9). Reads `vm_opcodes.def` and `vm_syscalls.def`, writes a `.hzp` program image (header + body). `python3 tools/hzasm.py prog.s` (`-l -` prints a listing). Run the result with `build-host/hzrun` |
| `test_hzasm.py` | Assembler tests together with the C VM: every instruction assembled, disassembled by `hzrun -d` and assembled again gives the same bytes; the examples run. `python3 tools/test_hzasm.py` |
| `hzsim/` | The HALTZ simulator: the firmware's VM task, system calls, console, GPU renderer and sound sequencer in an SDL2 window on the PC (C, CMake). Build: `cmake -S tools/hzsim -B build-sim` and `cmake --build build-sim`; run: `./build-sim/hzsim [-s saves.bin] [prog.hzp]`. See the root README |
| `test_hzsim.py` | Runs the examples in `hzsim -H` with typed keys and console keys and checks the saved screens. `python3 tools/test_hzsim.py` |
| `vm-examples/` | Example VM programs: `hello.s` (text, loop, recursive factorial), `echo.s` (keys, FRAME), `spin.s` (endless loop that prints its speed: the halt test), `play.s` (sprite, stick, keys, sound, LED). Show programs for HZI+ (`docs/hziplus-v1.md` section 6): `sort.s` (four sorting methods on 64 bars), `mandel.s` (the Mandelbrot set in 4.12 fixed point with a table of squares), `life.s` (Game of Life), `snake.s` (a tile game that plays itself, best score saved), `piano.s` (keys, a theremin, Ode to Joy), `scope.s` (the inputs as traces), `stars.s` (a 3D star field, frames a second), `banner.s` (LED-dot letters scrolled on the tile layer); 3D games `racer.s` (a three-lane road), `maze3d.s` (a new hedge maze each round, its wall mesh built by the program), `meteor.s` (a ship and rocks). Second set: `blocks.s` (a falling-block game, the CPU plays the demo by rating every place), `bunker.s` (a ray-cast first-person shooter, data in `bunker/`), `shadow.s` (1-bit video attached to the image, read with DATA_READ; `shadow/clip.hzv`), `voxel.s` (a voxel landscape, `voxel/`), `plasma.s`, `fire.s`, `matrix.s`, `spiro.s`, `firework.s`, `mazegen.s` (depth-first carving, breadth-first solving), `hanoi.s` (recursion, stack depth via GETSP), `bits.s` (binary for school visitors), `bricks.s` (the knob is the bat), `cave.s` (one button), `jukebox.s` (public-domain tunes, two voices, a piano roll) |
| `gen_bunker.py` | BUNKER's data: palette (4 shades of 64 colours), wall textures, the drone, the gun sprites, ray tables, the level and the demo's walk (found by BFS, cut into straight lines). Writes `vm-examples/bunker/*.bin`; `--check` |
| `gen_voxel.py` | VOXEL's island (diamond-square height map), palette and column angles: `vm-examples/voxel/*.bin`; `--check` |
| `gen_video.py` | SHADOW's video stream (`vm-examples/shadow/clip.hzv`): with no options the built-in clip (drawn by code, with an original tune); `--video FILE` converts any video through ffmpeg (`--fps`, `--size`, `--threshold`, `--invert`, `--start`, `--length`, `--notes`). Then run `gen_vm_builtin.py` to build it in |
| `gen_models.py` | The 3D games' models (car, traffic, cone, crate, tree, coin, road, ground, gem, floor, ship, rock, laser, boom), built from boxes, pyramids and prisms and passed through `gen_mesh.py`: `python3 tools/gen_models.py car` prints the hzasm tables (`--list`). The tables at the end of the game sources come from it |
| `gen_vm_builtin.py` | Writes `firmware/cpu-s3/src/vm_builtin.c`: the example programs (hello, spin, play, cube3d, visitors, busdemo and the show programs, 32 in all; attached data such as SHADOW's video goes in with them) as images built into the S3 firmware, with a one-line description each for the launcher (bring-up keys 1-9: the first nine). Run after changing them; `--check` only tells whether it is up to date |
| `gen_gpu_tables.py` | Writes `shared/haltz_proto/src/gpu_tables.c` (GPU default palette and font) from the palette in the script and `shared/haltz_proto/assets/font8x8.txt`. Run it after editing either; `--check` only tells whether the C file is up to date. Standard library only, no venv needed: `python3 tools/gen_gpu_tables.py` |

Set up a virtual environment once:

```bash
python3 -m venv tools/.venv
```

```bash
tools/.venv/bin/pip install -r tools/requirements.txt
```
