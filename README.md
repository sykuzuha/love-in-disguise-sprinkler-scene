# *Love in Disguise* Sprinkler Scene

For this project we are simulating sprinklers in 3d inspired by the 2026 Korean Drama *Love in Disguise*. The project will simulate thousands of water droplets using particle physics and use parallel computing to improve performance. The final result will be an animated romantic scene with synchronized sprinklers and realistic water movement.

Inspiration Scene:
<img width="1470" height="664" alt="Screenshot 2026-11-30 at 2 51 26 AM 1" src="https://github.com/user-attachments/assets/71fbaf2b-8ff6-4328-8f65-f61e80a2880c" />

Our current rendered scene:

https://github.com/user-attachments/assets/a9b22503-c0ab-4024-bc94-3be9e4944daf


We currently have six sprinklers that launch water in the shape of a heart. The sprinklers use particle physics to simulate real water droplets. 

## Build

Requirements: CMake 3.16 or newer and a C++17 compiler.

```sh
cmake -S . -B build
cmake --build build
./scripts/run.sh
```

OpenMP and OpenGL integration can be enabled independently when their development libraries are available:

```sh
cmake -S . -B build -DSPRINKLER_ENABLE_OPENMP=ON -DSPRINKLER_ENABLE_OPENGL=ON
cmake --build build
```

On macOS, Apple Clang may require a separate OpenMP installation and a compiler configured to find it. OpenGL windowing and model loading dependencies have not yet been selected.

## Layout

- `src/` and `include/`: application source and headers
- `assets/models/`: character and scene models
- `assets/shaders/`: rendering shaders
- `benchmarks/`: future performance evaluation code
- `results/`: future benchmark output

The current prototype renders one sprinkler with two ballistic streams sweeping uniformly in opposite directions, projected into 2D. OpenGL rendering, 3D characters, and benchmarks are not implemented yet. Sprinkler emission and particle updates use OpenMP.

## Run and save a video

With a C++17 compiler and FFmpeg installed, run:

```sh
./scripts/run.sh
```

The script builds and runs the sprinkler prototype and writes `results/sprinkler_scene.mp4`, looping the animation for the duration of `assets/models/Love in Disguise OST .m4a` and adding that audio track. It streams generated frames directly to FFmpeg and does not require a display. Running the script again replaces the previous video. FFmpeg must include the `libx264` and AAC encoders; `ffprobe` is also required.

## Submit a job on USC Discovery

Copy the project to Discovery, and make sure a C++17 compiler and FFmpeg with `libx264` are available in your environment. Use `module spider gcc` and `module spider ffmpeg` to check available modules, and load the appropriate modules before submission. If FFmpeg is not available as a module, it must be provided separately. The job inherits your environment by default.

From the project directory, submit the job with:

```sh
./scripts/submit.sh
```

To use a specific project account, run `./scripts/submit.sh --account=YOUR_PROJECT_ID`. Additional `sbatch` options can also be passed to the script. The job requests four CPUs on the `main` partition, 2 GB of memory, and ten minutes. Once it finishes, the video is saved to `results/sprinkler_scene.mp4`; job output and errors are saved to `results/slurm-JOBID.out`. Check progress with `squeue --me`. Each run replaces the same video, so avoid running multiple jobs at once in the same project directory.

Discovery execution has not been tested from this environment. See [USC's running jobs guide](https://www.carc.usc.edu/user-guides/hpc-systems/using-our-hpc-systems/running-jobs) for accounts and job monitoring.

The posed characters from `assets/models/poses.glb` are baked into a static camera-aligned layer using their original relative transforms with a shared rotation about the vertical axis. To rebuild that layer after changing the model or camera, install Python Pillow and run `python3 tools/render_model.py` from the project root. The headless renderer reads the baked layer, so Pillow is not needed on Discovery. The layer uses approximated texture colors and does not depth-sort against the water.

The run script requires an OpenMP-capable C++ compiler and uses four threads by default (or the Slurm CPU allocation). Set `CXX` to select a compiler and `OMP_NUM_THREADS` to set the number of threads. On Discovery, load an OpenMP-capable GCC module before submitting. For example: `CXX=g++ OMP_NUM_THREADS=4 ./scripts/run.sh`.
