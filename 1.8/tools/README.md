# PC JPEG Receiver

`receive_jpeg.py` receives framed JPEG images from the STM32 USB CDC virtual COM port.

## Install

```powershell
py -m pip install pyserial
```

Optional live preview:

```powershell
py -m pip install opencv-python numpy
```

## Usage

```powershell
cd <project-root>\tools
py .\receive_jpeg.py COM9
```

With live preview:

```powershell
py .\receive_jpeg.py COM9 --show
```

Save every 5th frame:

```powershell
py .\receive_jpeg.py COM9 --save-every 5
```

Output directory:

```text
tools/captures_jpeg
```

## Frame Protocol

The MCU sends:

```text
16-byte header + JPEG payload
```

Header format:

```python
struct.unpack_from("<4sHHIHH", header)
```

Fields:

| Field | Meaning |
| --- | --- |
| magic | `b"JPEG"` |
| width | image width |
| height | image height |
| payload_len | JPEG byte length |
| seq | frame sequence |
| reserved | reserved |

The payload is validated by checking:

```text
SOI: FF D8
EOI: FF D9
```

## Useful Output

Normal frame:

```text
Found header: seq=0 800x600 payload=xxxxx format=jpeg
frames=1 seq=0 800x600 jpeg ...
```

If the script repeatedly prints debug text but no `Found header`, the MCU is not sending valid framed JPEG payloads yet.

