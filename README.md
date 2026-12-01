# Module 4: Tangible Notification System - Subway Arrivals Tracker

Taking the subway every day in NYC, I often check Google Maps to figure out when to leave my apartment. I made this physical subway arrival timer so I can see when the next train is coming at a glance. It was inspired by subway arrival screens and the Traintrackr NYC subway circuit board.

A servo arm shaped like a subway car moves left as the next train gets closer, then resets for the following train. The ESP32 screen shows the subway line, station, direction, and upcoming arrival times. The project uses live MTA data from the [MTA API](https://www.mta.info/developers), processed by a Flask server running on a laptop.

You can read more about my implementation at [this blog article](https://app.notion.com/p/Module-4-Tangible-Notification-System-Subway-Arrivals-Tracker-42fd5c8d2dcb8073a7e1d8b702660bd8?source=copy_link), which details how this was implemented, my design process, and technical challenges.

## Project Video
https://github.com/user-attachments/assets/c4e60371-1136-4258-a6b9-27a10b68effd




## Project Materials

- ESP32 LILYGO TTGO T-Display
- Servo motor and 3D printed servo arm
- 3D printed ESP32 and servo stand

The CAD files for the 3D printed arm and stand are in the [cad folder](cad/).

## Recreating the Project

Print the stand and subway car arm using the files in the [cad folder](cad/), then assemble them with the ESP32 and servo. With the ESP32 powered by the USB, connect the servo wires:

- Power (red): connect to the pin labeled 5V on the T-Display
- Ground (brown): connect to the G (ground) pin next to the 5V pin
- Signal (orange): connect to GPIO 27, labeled 27

To configure the ESP32:

- Open `arduino.ino` from the [arduino folder](arduino/)
- Install the TFT_eSPI, ESP32Servo, and Arduino_JSON libraries
- Setup the Wi-Fi details and laptop IP in `Config.h` (in the arduino folder) as described below, then upload the sketch to the ESP32

The Flask server must be running on your laptop while using this device. You can run the server using the commands below. While running, the laptop must stay on, be awake, and connected to Wifi. A common source of failure is a changed Wifi IP address, since the IP address can change when re-connected to the Wifi. 

### Run the Flask server

From the project folder, run the following in the terminal:

```sh
python3 -m venv .venv  # first time only
.venv/bin/python -m pip install -r Python/requirements.txt
.venv/bin/python Python/app.py
```

Check that it’s running at http://127.0.0.1:5001/arrivals. Leave the terminal open and the server running while operating the ESP32, since it needs the data from the Flask server. Press Control-C to stop it.

### Change Wi-Fi or the server IP

Open `arduino/Config.h`:

- Wifi is set to Barnard Guest with an empty password. To use another network, edit `WIFI_SSID` and `WIFI_PASSWORD`.
- In `SERVER_URL`, replace the IP address with your laptop’s current Wi-Fi IP. Keep `http://`, `:5001`, and `/arrivals`.

On the Mac, find the laptop’s IP in System Settings → Wi-Fi → Details → TCP/IP. The laptop and ESP32 need to be on the same network.

Check the laptop’s IP again after reconnecting or switching Wi-Fi networks. If it changes, update `SERVER_URL` in `Config.h`. After changing the settings, upload `arduino/arduino.ino` again in Arduino IDE.
