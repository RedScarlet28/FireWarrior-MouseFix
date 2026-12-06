# Fire Warrior Mouse Fix

Removes the mouse acceleration and speed cap in **Warhammer 40,000: Fire Warrior** (PC, 2003).
With this fix, turning follows the mouse 1:1 at any frame rate.

## Install

1. Download `FW_MouseFix_1.0.zip` from [Releases](../../releases).
2. Copy `dinput8.dll` and `mousefix.ini` into the game folder, next to `FireWarrior.exe`.
3. Start the game. You may need to lower the mouse sensitivity in `FWPCConfig.exe`, because small
   movements are no longer shrunk.

To uninstall, delete `dinput8.dll` and `mousefix.ini`.

Tested on the GOG version. The fix checks the game's code before changing it. On a different exe
it changes nothing and says so in `mousefix.log`.

## Settings (`mousefix.ini`)

| Key | Default | Meaning |
|---|---|---|
| `fix` | 1 | Remove the stick speed cap and the stick power curve |
| `drain` | 1 | Read every mouse event each frame (high polling rate mice, low frame rates) |
| `scale` | 1.0 | Multiplies mouse movement |
| `log` | 1 | Write `mousefix.log` |

## What was wrong

The PC version runs the mouse through the PS2 thumbstick code (class `cJoypadInputState`):

1. **Speed cap.** `FUN_0048D670` converts mouse counts into a stick value
   (`counts * sens * 0.033 / frame_time`) and clamps it to `±(1 + 0.025 * mMouseSens)`.
   At sensitivity 22, any motion faster than about 1,600 counts per second is cut off, so fast
   movements "slow down".
2. **Power curve.** `FUN_004956B0` raises the stick value to a power (`stick^(n+1)`), as console
   games do for thumbsticks. Small movements shrink and larger ones grow. This is the
   "acceleration".
3. **Lost events.** The mouse poll `FUN_0052C020` reads at most 64 buffered DirectInput events
   per frame. A 1000 Hz+ mouse at a lower frame rate sends more than that, so motion is lost or
   delayed.

After these steps the game turns the camera linearly (`yaw += turn_speed * value * frame_time`).

## What the fix does

`dinput8.dll` is a proxy that forwards to the system DirectInput and:

- turns the 4 clamp branches (`0x48D782`, `0x48D7A0`, `0x48D7E4`, `0x48D7FA`) and the 2
  power-curve loops (`0x495737`, `0x49577F`) into jumps, in memory only, so `FireWarrior.exe`
  is never modified;
- raises the mouse buffer from 64 to 1024 events and gives the game the whole buffer each frame
  as one X and one Y event.

Turning is then `mouse counts × a constant`, independent of frame rate.

## Build

You need Visual Studio (MSVC x86 tools) and the Windows 10/11 SDK.

```
powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1
```

## License

MIT. See [LICENSE](LICENSE).
