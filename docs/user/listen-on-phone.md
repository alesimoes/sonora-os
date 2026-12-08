# Listen on Phone

Hear Sonora's monitor output on a phone, through its web browser, while you
are away from the desk: in the live room, beside a singer, or on the sofa.
The phone also shows the counter, the transport state and two level meters,
and has a play/stop button. Decided in ADR-0361.

## Use it

1. **Setup > Listen on Phone…** opens the window. The switch is **Off**
   every time Sonora starts; nothing about it is saved.
2. Switch it **On**. The window shows an address and its QR code, how many
   phones are listening, and whether there is audio to hear.
3. Scan the QR code with the phone's camera, or type the address in its
   browser. The phone must be on the same network as the computer.
4. On the phone, tap the headphones button to hear the monitor output. The
   big button plays and stops. **Delay** sets how much audio the phone holds
   before it plays: raise it if the sound breaks up on Wi-Fi.
5. Switch it **Off**, or quit Sonora, and the page stops working. The next
   time you switch it on the address is a new one.

The page is in Portuguese on a phone set to Portuguese and in English
otherwise.

## During a take

While a take is recording, or Record is armed and waiting for Play, the
phone's button is locked and the page says so. The engine refuses the
phone's play and stop in those states anyway: a phone can never start a
take, end one, or take record-ready back. It can only play and stop plain
playback.

## What you hear

The two channels of the monitor output (`sonora:out_1` and `sonora:out_2`),
as they leave the engine, at the session's rate, about a fifth of a second
late plus the delay you set. Up to four phones can listen at once.

When the engine is not running on JACK or PipeWire (the ALSA direct, the
multi-device or the fake backend), there is nothing to tap: the window says
"No audio to hear" and the phone's headphones button reads "no audio from
Sonora". The counter and the play button still work.

## Security

- Use it on a network you trust. The page is plain HTTP: someone who can
  read the traffic of your network can hear the mix and see the address.
- The address holds a random secret, new each time you switch on. Without
  it every request is answered "not found".
- Only devices on the same local subnet are served. The helper binds one
  private address (never all of them), checks the `Host` the browser sends,
  and accepts play and stop only from its own page.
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
  the phone beyond play and stop.
- The computer needs an address on a local network already: Sonora does not
  set up the network or Wi-Fi. Without one, switching on says so.
- Not yet measured on real hardware: the end-to-end delay on Android and
  iPhone, and that joining the audio graph during a take causes no dropout
  (ADR-0361, "Unverified").
