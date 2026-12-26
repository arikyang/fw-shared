#!/bin/sh
# 共用工具：準備 nRF Connect SDK 與 BabbleSim（在電腦上模擬多台 BLE 裝置）
#
#   NCS=資料夾 sh setup.sh        下載並建置到那個資料夾，約 2 GB。再執行一次會跳過做好的
#
# 之後用 bsim.py 執行模擬。用 nrf54l15bsim 等 board 建置韌體：
#   ZEPHYR_BASE=$NCS/zephyr ZEPHYR_TOOLCHAIN_VARIANT=host BSIM_OUT_PATH=$NCS/tools/bsim \
#   BSIM_COMPONENTS_PATH=$NCS/tools/bsim/components cmake -GNinja -S 程式 -B 輸出 -DBOARD=nrf54l15bsim/nrf54l15/cpuapp
#
# 只在 Ubuntu 24.04、NCS v3.4.3 試過。先裝好：
#   apt-get install git cmake ninja-build device-tree-compiler gcc-multilib libfftw3-dev
#   python3 -m venv 某處 && . 某處/bin/activate && pip install setuptools wheel west     （不用 venv 時 west 可能裝不起來）
case "$1" in -h|--help) sed -n '2,/^case/s/^# \{0,1\}//p' "$0"; exit ;; esac
set -e
: "${NCS:?請先設定 NCS 要放的資料夾，用法執行 setup.sh --help}"
mkdir -p "$NCS" && cd "$NCS"
[ -d nrf ] || git clone -q --depth 1 -b "${NCS_VERSION:-v3.4.3}" https://github.com/nrfconnect/sdk-nrf nrf
[ -d .west ] || west init -l nrf
west config manifest.group-filter -- +babblesim
west update -n -o=--depth=1 zephyr
west update -n -o=--depth=1 bsim
# 只抓用得到的。經由 zephyr 匯入的專案，west 不讓單獨更新，所以直接抓 manifest 指定的版本
west list -f '{name} {path} {url} {revision}' | grep -E '^(nrfxlib|hal_nordic|mcuboot|mbedtls|oberon-psa-crypto|tf-psa-crypto|trusted-firmware-m|cmsis|cmsis_6|nrf_hw_models|segger|libmetal|open-amp|qcbor|babblesim[^ ]*) ' |
sort -k2 | while read -r name path url rev; do
    [ -d "$path/.git" ] && continue
    mkdir -p "$path" && git -C "$path" init -q
    git -C "$path" fetch -q --depth 1 "$url" "$rev" && git -C "$path" checkout -q FETCH_HEAD
    echo "$name"
done
pip install -q -r zephyr/scripts/requirements-base.txt
make -C tools/bsim everything -j"$(nproc)" >/dev/null
