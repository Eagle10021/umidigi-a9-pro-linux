# Your phone's name

The name shows up in three places.

| Where | How to set it |
|---|---|
| Network, Bluetooth, and other computers | The first part of `rootfs/build.sh "NAME" ...`. Later: `sudo hostnamectl hostname NAME` |
| The phone's folders on a computer | Set together with it. Later: the `product` line in `/etc/umtprd/umtprd.conf` |
| Start animation | `boot/pack.sh "NAME"`, then make and write the image again |

The line below the name in the animation can be changed too: `boot/pack.sh "NAME" "ANY TEXT"`. Names can have letters, numbers, spaces and dashes; long ones get smaller letters.

To look at the animation without installing it, run the program on any 64-bit ARM Linux: `bootanim FILE 30 6` writes raw pictures (1080 x 2340, BGRX), which `ffmpeg -f rawvideo -pix_fmt bgr0 -s 1080x2340 -r 30 -i FILE start.mp4` turns into a video.
