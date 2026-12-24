#!/usr/bin/env bash
# Publish the Iroha SDK locally for development and testing.
set -euo pipefail

platform=linux
architecture=
mode=release
configure_options=()
while (( $# )); do
    case "$1" in
        -h|--help)
            cat <<'HELP'
Usage: publish-local.sh [-p PLATFORM] [-a ARCH] [-m debug|release] [-- XMAKE_OPTIONS...]
Defaults: Linux, host architecture, release, and the Clang toolchain.
HELP
            exit 0
            ;;
        -p|--platform|-a|--architecture|-m|--mode)
            if (( $# < 2 )) || [[ -z "$2" || "$2" == -* ]]; then
                printf 'Missing value for %s\n' "$1" >&2
                exit 2
            fi
            case "$1" in
                -p|--platform) platform=$2 ;;
                -a|--architecture) architecture=$2 ;;
                -m|--mode) mode=$2 ;;
            esac
            shift 2
            ;;
        --)
            configure_options=("${@:2}")
            break
            ;;
        *)
            printf 'Unknown option: %s (see --help)\n' "$1" >&2
            exit 2
            ;;
    esac
done

case "$mode" in
    debug|release) ;;
    *)
        printf 'Invalid mode: %s (expected debug or release)\n' "$mode" >&2
        exit 2
        ;;
esac

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
export XMAKE_CONFIGDIR="$PWD/build/sdk-config"
if [[ -z "$architecture" ]]; then
    architecture=$(xmake lua -c 'print(os.arch())')
fi

xmake f -p "$platform" -a "$architecture" -m "$mode" --toolchain=clang \
    --iroha-sdk=y -o build/sdk-build "${configure_options[@]}"
xmake build clockwork-qt
xmake build parlay

for component in iroha clockwork clockwork-qt parlay; do
    xmake install --packages=n -o "build/sdk/$platform/$architecture/$mode/$component" "$component"
done
cp -- build-rules/sdk-packages.lua build-rules/qt-android-apk.lua build/sdk/
