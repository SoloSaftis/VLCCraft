# Connecting a TV and home theater receiver

**Start with a direct HDMI cable.** Connect the PC to an HDMI input on the receiver and the receiver's monitor output to the TV. Select the corresponding HDMI audio output on the PC. Check the resolution, refresh rate, HDR and audio formats you want before buying an adapter.

| Goal | Connection and checks |
|---|---|
| Picture, stereo or surround sound | HDMI is enough when the PC, receiver, TV and cables support the desired formats. Start with decoded PCM. |
| Dolby TrueHD, Atmos or DTS-HD | Use a compatible bitstream from a local source and enable **Pass compressed audio to the receiver**. Check the receiver's **input signal** separately from its listening mode. A plain AAC track generally plays as PCM. |
| Control the PC with the TV remote | Try the existing HDMI connection first. The PC hardware and driver must expose CEC. If they do not, consider a supported USB CEC interface or an active DisplayPort-to-HDMI adapter with verified CEC tunneling. |
| Audio from a TV app or a source plugged into the TV | Connect the TV and receiver ports labeled ARC/eARC. Enable the return channel on both and select the TV audio input on the receiver. Check the supported formats of that TV, including any restrictions on forwarding DTS or lossless audio. |

## Do I need an adapter?

Working video and audio do not guarantee that the PC can exchange CEC commands. On Linux, check the [kernel CEC hardware and adapter guide](https://www.kernel.org/doc/html/latest/admin-guide/media/cec.html). Confirm the exact adapter model, firmware, GPU driver, video bandwidth, HDR and audio compatibility. Some adapters expose a CEC device without a functioning connection to the TV.

One tested UGREEN DisplayPort-to-HDMI adapter on an AMD GPU with amdgpu carried 3840×2160 at 120 Hz, HDR10, TrueHD Atmos and DTS-HD. Both the TV and receiver answered CEC queries. The exact adapter SKU was unavailable. Other UGREEN models may differ. If direct HDMI already works for audio and video, a suitable USB CEC interface can add control while keeping the existing video route. Check any inline device's bandwidth before purchase.

## Understand the audio readouts

- **Source** describes the selected track, including its language, codec and channel count.
- **PCM profile** describes the current computer output. A receiver may advertise eight PCM channels while the desktop uses six. VLCCraft labels a layout only when the channel map is clear. A 5.1.2 room normally uses a 5.1 PCM bed for ordinary 5.1 content. Choosing 7.1 solely because the room has seven speakers can map heights incorrectly.
- **Receiver input** shows what arrived. For example, a player can decode a 96 kHz track while the desktop sends 48 kHz PCM. With passthrough, the HDMI carrier rate can differ from the original sample rate.
- **Receiver output** shows the active listening mode and output channels. A 5.1 signal can be upmixed to 5.1.2. The displayed count can change from one mode to another without any speaker wiring changes. Check the receiver's setup screen for the installed layout.

On Linux, open the audio track menu to refresh output details. Native PipeWire uses `pw-dump`. PulseAudio uses `pactl`. Automatic track selection prioritizes compatible tracks when opening a file. Set an audio language preference if language matters more than channel count. Changing devices should preserve manual track selections.

With a matched HDMI sink, the Linux build can show CEC names and system audio mode using `cec-ctl` from v4l-utils. It skips ambiguous multi-display and multi-adapter cases. For supported Onkyo devices, **Advanced → Audio → Detect receiver status on the local network** enables local discovery using Avahi and read-only eISCP audio queries. This requires an identifiable Onkyo HDMI endpoint, a single matching local IPv4 announcement and network control availability. Discovery uses service advertisements only. Playback stays on HDMI. No media is sent over the network by the query. Disabled discovery, unsupported models, missing tools and absent replies leave the local profile available. Check the displayed HDMI input against the actual cable.

## Check CEC separately

Enable HDMI-CEC on the receiver and TV. Samsung calls this Anynet+. With a configured Linux playback device, use these read-only checks. Replace the device path with the one for your display.

```sh
cec-ctl --list-devices
cec-ctl -d /dev/cec0
cec-ctl -d /dev/cec0 -t0 --give-osd-name
cec-ctl -d /dev/cec0 -t5 --give-osd-name --give-system-audio-mode-status
```

Address 0 is the TV. Address 5 is the audio system. A reply confirms communication. Test remote Pause and Play individually with a local file. If a key does nothing, check the active input, the PC's CEC playback address, remote passthrough and desktop media-key handling. An unsupported command can fail even when other queries work.

## Verify the return path

[eARC](https://www.hdmi.org/spec2sub/enhancedaudioreturnchannel) carries sound from the TV back to the receiver. PC → receiver → TV sends the PC audio directly to the receiver. That route works independently of eARC. CEC system audio, an ARC setting of Auto and a list of HDMI codecs cannot prove eARC is active.

To check eARC, play a known supported source through the TV, select TV audio on the receiver and read the connection status on both devices. Record ARC or eARC separately from codec and channel count. A streaming app playing compressed Dolby Digital Plus alone cannot distinguish the two. Restore the original receiver input when done.
