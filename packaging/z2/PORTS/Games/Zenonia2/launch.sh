#!/bin/sh
cd "$(dirname "$0")"
export LD_LIBRARY_PATH=/lib:/config/lib:/customer/lib:/mnt/SDCARD/.tmp_update/lib:/mnt/SDCARD/miyoo/lib:$LD_LIBRARY_PATH
./zenonia2_wrapper "Zenonia 2.apk" > zenonia2.log 2>&1
if [ -e /sys/class/gpio/gpio48/value ]; then
    echo 1 > /sys/class/gpio/gpio48/value
fi
