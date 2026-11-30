#!/bin/sh
cd "$(dirname "$0")"
export LD_LIBRARY_PATH=/lib:/config/lib:/customer/lib:$LD_LIBRARY_PATH
./zenonia3_wrapper "Zenonia 3.apk" > zenonia3.log 2>&1
if [ -e /sys/class/gpio/gpio48/value ]; then
    echo 1 > /sys/class/gpio/gpio48/value
fi
