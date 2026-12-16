"""Save push-to-talk clips from the mic test:  python3 mic_record.py <folder> [minutes]
Each hold of the button becomes <folder>/clip_<time>.wav, with its length and level printed.
Unplug and replug the board first if nothing arrives."""
import array, glob, math, os, select, struct, sys, termios, time, wave

folder = sys.argv[1]; minutes = float(sys.argv[2]) if len(sys.argv) > 2 else 10
os.makedirs(folder, exist_ok=True)
port = os.environ.get("PORT") or sorted(glob.glob("/dev/cu.usbmodem*"))[0]  # PORT=/dev/cu.usbmodemXXXX picks a board
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd); a[4] = a[5] = termios.B115200; a[3] &= ~(termios.ICANON | termios.ECHO); termios.tcsetattr(fd, termios.TCSANOW, a)
os.write(fd, b"STREAM 1\n")  # the dongle sends clip frames only when asked (it is also a USB mic and keyboard now)

def save(pcm):
    if len(pcm) < 1600: print("  (too short, skipped)", flush=True); return
    stamp = time.strftime("clip_%H-%M-%S"); name = os.path.join(folder, stamp + ".wav"); n = 2
    while os.path.exists(name): name = os.path.join(folder, f"{stamp}_{n}.wav"); n += 1  # never overwrite
    with wave.open(name, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000); w.writeframes(pcm.tobytes())
    rms = math.sqrt(sum(v * v for v in pcm) / len(pcm))
    print(f"saved {name}  {len(pcm) / 16000:.1f} s  peak {max(abs(v) for v in pcm)}  rms {rms:.0f}", flush=True)

raw = open(os.environ["RAW"], "ab") if os.environ.get("RAW") else None
buf = bytearray(); clip = None; end = time.time() + minutes * 60
print(f"listening on {port} for {minutes:g} min; hold the button to record", flush=True)
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 0.2)
    if not r: continue
    try: chunk = os.read(fd, 65536)
    except BlockingIOError: continue
    if raw: raw.write(chunk); raw.flush()  # RAW=<file> keeps the exact bytes, for debugging the stream
    buf += chunk
    while True:
        j = buf.find(b"W")
        if j < 0: buf.clear(); break
        if j: del buf[:j]
        if len(buf) < 4: break
        kind = buf[1:2]
        # Markers are exactly W S 0 0 and W E 0 0. Audio bytes can hold W S or W E by chance, which used to
        # split one hold into many short clips when the stream lost its place (2 Dec)
        if kind in (b"S", b"E") and buf[2:4] != b"\0\0": del buf[:1]; continue
        if kind == b"S": clip = array.array("h"); print("recording...", flush=True); del buf[:4]
        elif kind == b"E":
            if clip is not None: save(clip)
            clip = None; del buf[:4]
        elif kind == b"R":
            n = struct.unpack_from("<H", buf, 2)[0]
            if n != 256: del buf[:1]; continue
            if len(buf) < 4 + 2 * n: break
            if clip is not None: clip.frombytes(bytes(buf[4:4 + 2 * n]))
            del buf[:4 + 2 * n]
        else: del buf[:1]
os.close(fd)
