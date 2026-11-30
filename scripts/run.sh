#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$project_dir"

compiler="${CXX:-c++}"
if ! command -v "$compiler" >/dev/null 2>&1; then
    echo "Error: C++ compiler not found: $compiler" >&2
    exit 1
fi
if ! command -v ffmpeg >/dev/null 2>&1; then
    echo "Error: ffmpeg is required to save the video." >&2
    exit 1
fi

audio_file="assets/models/Love in Disguise OST .m4a"
if [[ ! -f "$audio_file" ]]; then
    echo "Error: audio file not found: $audio_file" >&2
    exit 1
fi
if ! command -v ffprobe >/dev/null 2>&1; then
    echo "Error: ffprobe is required to determine the audio duration." >&2
    exit 1
fi
audio_duration="$(ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 "$audio_file")"
if [[ ! "$audio_duration" =~ ^[0-9]+([.][0-9]+)?$ ]] || [[ "$audio_duration" == 0 ]]; then
    echo "Error: could not determine a valid audio duration." >&2
    exit 1
fi
mkdir -p build results
work_dir="$(mktemp -d "${TMPDIR:-/tmp}/sprinkler-scene.XXXXXXXX")"
trap 'rm -rf "$work_dir"' EXIT
openmp_flags=(-fopenmp)
if [[ "$(uname -s)" == Darwin ]] && "$compiler" --version | head -1 | grep -q 'Apple clang'; then
    if ! command -v brew >/dev/null 2>&1 || ! omp_prefix="$(brew --prefix libomp 2>/dev/null)" || [[ ! -f "$omp_prefix/include/omp.h" ]]; then
        echo "Error: Apple Clang requires libomp. Install it or set CXX to an OpenMP-capable compiler." >&2
        exit 1
    fi
    openmp_flags=(-Xpreprocessor -fopenmp "-I$omp_prefix/include" "-L$omp_prefix/lib" -lomp)
fi
if ! "$compiler" -std=c++17 -O2 src/main.cpp "${openmp_flags[@]}" -o build/sprinkler_scene; then
    echo "Error: an OpenMP-capable compiler is required. Set CXX to its executable." >&2
    exit 1
fi
export OMP_NUM_THREADS="${OMP_NUM_THREADS:-${SLURM_CPUS_PER_TASK:-4}}"
# Stream RGB frames directly to FFmpeg so no display or temporary frames are needed.
./build/sprinkler_scene | ffmpeg -hide_banner -loglevel error -y \
    -f rawvideo -pixel_format rgb24 -video_size 960x540 -framerate 60 -i pipe:0 \
    -c:v libx264 -pix_fmt yuv420p "$work_dir/scene.mp4"

# Repeat the animation as needed and end at the audio duration.
ffmpeg -hide_banner -loglevel error -y \
    -stream_loop -1 -i "$work_dir/scene.mp4" -i "$audio_file" \
    -map 0:v:0 -map 1:a:0 -t "$audio_duration" \
    -c:v libx264 -pix_fmt yuv420p -af volume=12dB -c:a aac -movflags +faststart results/sprinkler_scene.mp4

echo "Saved video to results/sprinkler_scene.mp4"
