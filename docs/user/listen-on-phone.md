# Listen on Phone

Hear Sonora's monitor output on a phone, through its web browser, while you
are away from the desk: in the live room, beside a singer, or on the sofa.
The phone also shows the counter, the transport state and two level meters,
and has play/stop and back-to-start buttons. Decided in ADR-0361.

## Use it

1. **Setup > Listen on Phone…** opens the window. The switch is **Off**
   every time Sonora starts; nothing about it is saved.
2. Switch it **On**. The window shows an address and its QR code, how many
   phones are listening, and whether there is audio to hear.
3. Scan the QR code with the phone's camera, or type the address in its
   browser. The phone must be on the same network as the computer.
4. On the phone, tap **Play the sound on this phone** to hear the monitor
   output (the big play button does the same on its first tap). The same
   button then reads **Phone sound: on** or **off**.
5. Switch it **Off**, or quit Sonora, and the page stops working. Switch it
   on again and the address is the same one.

The page is in Portuguese on a phone set to Portuguese and in English
otherwise. If the connection drops, it reconnects by itself.

## Delay

There is nothing to set. The phone holds some audio in reserve so the sound
does not break: at least a fifth of a second in Automatic, more if the first
seconds show the network needs it. Every time the sound still breaks, it
holds more, by itself, up to one second. A new connection measures again.
**Settings > Delay** shows the reserve in use (and what the phone's own output
adds) and offers Low, Medium and High (0.12, 0.25 and 0.5 s) instead of
Automatic; these also increase if they break up. A phone with large audio
buffers may hold more than the number chosen. The phone remembers the choice.

## No sound from an iPhone's speaker

Turn the phone's volume up. The page asks iOS to play even with the silent
switch on; on an older iOS that cannot be asked, so turn silent mode off.

## Loudness and peak

The page shows short-term loudness (3 s) and integrated loudness in LUFS
(ITU-R BS.1770), and the sample peak in dBFS (not true peak) with a **CLIP**
mark at full scale. Integrated loudness counts while Sonora plays, starts
again on each new play (the first half second may be missed) and when you tap
it. All of it measures the monitor output as received, before the phone's
volume, and only while the sound is connected.

## Like an app

The first tap on the page puts it in full screen where the browser allows it
(**Settings** has the switch). iPhone Safari has no full screen for a page:
there a line at the top says to use **Add to Home Screen**.
**Add to Home screen** in the browser's menu makes an icon that opens the
same address. A browser may still open it with its bars, because the page is
plain HTTP and cannot be installed as an app.

## Back to start

**Back to start**, beside play, moves the playhead to the session start. If
Sonora is playing, it goes on playing from there.

## During a take

While a take is recording, or Record is armed and waiting for Play, the
phone's buttons are locked and the page says so. The engine refuses the
phone's play and stop in those states anyway, and the helper does not send
back-to-start in them: a phone can never start a take, end one, or take
record-ready back. It can only play, stop and rewind plain playback.

## What you hear

The two channels of the monitor output (`sonora:out_1` and `sonora:out_2`),
as they leave the engine, at the session's rate, late by the delay above plus
what Wi-Fi and the phone's own audio output add. Up to four phones can listen
at once.

When the engine is not running on JACK or PipeWire (the ALSA direct, the
multi-device or the fake backend), there is nothing to tap: the window says
"No audio to hear" and the phone says "No audio from Sonora". The counter and
the play button still work.

## Security

- Use it on a network you trust. The page is plain HTTP: someone who can
  read the traffic of your network can hear the mix and see the address.
- The address holds a random secret. Without it every request is answered
  "not found". It is kept on this computer (`~/.config/sonora/phone-token`,
  readable by you only) so a phone's shortcut keeps working: any phone that
  once had the address can listen again whenever the switch is on. **New
  address** in the window cuts them all off.
- Only devices on the same local subnet are served. The helper binds one
  private address (never all of them), checks the `Host` the browser sends,
  and accepts play, stop and back-to-start only from its own page.
- Nothing is changed in the computer's firewall.

## Firewall

The helper listens on TCP port **8737**. If the computer runs a firewall,
allow that port from your local network only. With ufw, for a network
192.168.1.0/24:

    sudo ufw allow from 192.168.1.0/24 to any port 8737 proto tcp

With firewalld:

    sudo firewall-cmd --add-rich-rule='rule family="ipv4" source address="192.168.1.0/24" port port="8737" protocol="tcp" accept'

Add `--permanent` (firewalld) to keep the rule after a restart. Port 8737 in
use by another program is an error, shown in the window; the helper never
picks another port.

Some Wi-Fi routers keep wireless devices apart ("client isolation", "AP
isolation", often on guest networks). There the phone cannot reach the
computer at all: use a network without it.

## Limits

- Linux only. On Windows the menu row is not shown.
- No internet access, no HTTPS, no other output pair, and no control from
  the phone beyond play, stop and back to start.
- The computer needs an address on a local network already: Sonora does not
  set up the network or Wi-Fi. Without one, switching on says so.
- Not yet measured on real hardware: the end-to-end delay on Android and
  iPhone, and that joining the audio graph during a take causes no dropout
  (ADR-0361, "Unverified").
