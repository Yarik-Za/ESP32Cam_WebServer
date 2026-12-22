# ESP32-CAM Web Server

A lightweight web-based camera system for the **AI Thinker ESP32-CAM** board.

The project provides a browser-based interface for viewing the camera stream and controlling camera settings over a local Wi-Fi network. No dedicated mobile application is required.

## Features

- **Live video streaming** — MJPEG stream served directly by the ESP32-CAM.
- **Web interface** — control the camera from a browser on a phone, tablet, or computer.
- **Wi-Fi configuration** — connect to a saved network or configure a new one through a setup access point.
- **Automatic reconnection** — attempts to reconnect when the Wi-Fi connection is lost.
- **mDNS support** — access the camera using `http://cam.local` instead of its IP address.
- **Camera controls** — adjust supported image and sensor settings through the web interface.
- **Flash LED control** — adjustable brightness with a safety limit.
- **On-demand camera initialization** — the camera is initialized when streaming is requested and stopped when streaming is inactive.
- **Optional Telegram notifications** — connection status and network information.

## Hardware

The project is designed for:

- AI Thinker ESP32-CAM
- OV2640 camera module
- MicroSD card slot (optional)
- USB-to-Serial adapter for programming

Other ESP32 camera boards may require pin configuration changes.

## Software Requirements

- [Visual Studio Code](https://code.visualstudio.com/)
- [PlatformIO IDE](https://platformio.org/install/ide?install=vscode)
- ESP32 Arduino framework
- Python (installed automatically with most PlatformIO setups)

## Installation

1. Clone the repository:

   ```bash
   git clone https://github.com/Yarik-Za/ESP32Cam_WebServer.git
   cd ESP32Cam_WebServer
   ```

2. Open the project in Visual Studio Code with PlatformIO installed.

3. Configure your private settings as described below.

4. Build the firmware:

   ```bash
   pio run -e esp32cam
   ```

5. Upload the firmware:

   ```bash
   pio run -e esp32cam -t upload
   ```

6. Upload the web interface filesystem:

   ```bash
   pio run -e esp32cam -t uploadfs
   ```

## Configuration

### Private settings

Some configuration values are private and should not be committed to the repository.

Create your local `include/secrets.h` using the provided public template, if available.

Use it for private credentials such as:

- Wi-Fi credentials, if configured there.
- Telegram bot token.
- Telegram chat ID.

**Never publish your real credentials or commit `include/secrets.h` to GitHub.**

### Wi-Fi setup

On the first boot, or when no saved Wi-Fi network is available, the device starts its configuration access point.

1. Connect to the ESP32-CAM setup network.
2. Open the configuration page at `192.168.4.1`.
3. Select your Wi-Fi network and enter its password.
4. Save the settings.

After a successful connection, the device switches to normal Wi-Fi station mode.

## Accessing the Camera

Once connected to the same local network, open:

```text
http://cam.local
```

You can also use the IP address printed in the serial monitor.

mDNS support depends on the client device and local network configuration. Access through `cam.local` may not work across separate networks or VPN connections without additional DNS configuration.

## Project Structure

```text
ESP32Cam_WebServer/
├── data/
│   ├── index.html
│   ├── css/
│   │   └── style.css
│   └── js/
│       ├── state.js
│       ├── api.js
│       ├── camera.js
│       ├── settings.js
│       ├── wifi.js
│       └── app.js
├── include/
│   ├── config.h
│   ├── wifi_manager.h
│   ├── camera_manager.h
│   ├── web_server.h
│   └── ...
├── src/
│   ├── ESP32Cam_WebServer.ino
│   ├── wifi_manager.cpp
│   ├── camera_manager.cpp
│   ├── web_server.cpp
│   └── ...
├── platformio.ini
└── README.md
```

- `src/` — firmware implementation.
- `include/` — headers and configuration.
- `data/` — web interface served by the ESP32-CAM.
- `platformio.ini` — PlatformIO build configuration.

## Development

Build the firmware:

```bash
pio run -e esp32cam
```

Build the web filesystem:

```bash
pio run -e esp32cam -t buildfs
```

Upload the web filesystem:

```bash
pio run -e esp32cam -t uploadfs
```

Run native tests:

```bash
pio test -e native
```

## Network and Security Notes

- The web interface uses HTTP and is intended for trusted local networks.
- Do not expose the camera's web server directly to the public internet.
- Use a VPN such as Tailscale for remote access where appropriate.
- Keep private credentials outside version control.

## Project Status

This project is under active development. Features, configuration options, and the web interface may change as development continues.

## License

A license has not yet been specified. Check the repository for updates.