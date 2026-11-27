#!/bin/sh
# wrx-bt-audio (Pi, user service): keeps the car's Bluetooth audio receiver
# connected, through the USB Bluetooth adapter only. The built-in adapter
# stays for the phone (wireless Android Auto); its radio is shared with
# Wi-Fi, and audio through it crackled.
#
#   WRX_BT_ADAPTER   USB adapter address   (TP-Link UB500)
#   WRX_BT_SPEAKER   receiver address      (UGREEN CM309, plugged into AUX)
# Pair once by hand on that adapter (bluetoothctl: select, pair, trust).
ADAPTER=${WRX_BT_ADAPTER:?Set WRX_BT_ADAPTER locally}
SPEAKER=${WRX_BT_SPEAKER:?Set WRX_BT_SPEAKER locally}
SINK=bluez_output.$(echo "$SPEAKER" | tr : _).1

connected() { bluetoothctl info "$SPEAKER" 2>/dev/null | grep -q "Connected: yes"; }

was=0
while true; do
    if connected; then
        if [ $was = 0 ]; then
            echo "wrx-bt-audio: $SPEAKER connected"
            # Android Auto plays straight to the receiver. Not through the
            # echo canceller (wrx_speaker): it pairs the webcam mic and the
            # receiver, two clocks, and crackled constantly (car, 2026-11-26).
            # Cost: the mic (wrx_mic) no longer removes the car speakers.
            sleep 2
            pactl set-default-sink "$SINK"
            # Mic: the webcam straight, not wrx_mic (the echo canceller dropped out
            # constantly between the webcam and Bluetooth clocks, 2026-11-26).
            if [ -n "$WRX_BT_MIC" ]; then pactl set-default-source "$WRX_BT_MIC"; fi
        fi
        was=1
    else
        [ $was = 1 ] && echo "wrx-bt-audio: $SPEAKER disconnected, reconnecting"
        was=0
        printf 'select %s\npower on\nconnect %s\n' "$ADAPTER" "$SPEAKER" | bluetoothctl > /dev/null 2>&1
        sleep 8
    fi
    sleep 5
done
