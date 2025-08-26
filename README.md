## Project: M5Stack Atom-S3 Emoji Display
This project consists in the use of a programmed AtomS3 to display one's keyboard emojis from a web page. 

Thus, in this reposistory you can find the M5Stack Atom S3 code (hopefully well commented) and main libraries and bugs. 

## Funcionalities
- Autosave the last emoji sent before system shutdown
- Presents image with as much quality as possible (128x128 screen resolution)
- Web control
- Code implemented using *C++/Arduino* for ESP32-S3 microcontroller. 

## Needed hardware
- M5Stack AtomS3 with ESP32-S3 or similar
- USB-C cable
- Propper power supply (5V)

## Libraries update
- This code was designed to work both with PlatformIO and Arduino. Therefore, the only library in the supposed folder is the ArduinoJson one because doesn't come embedded on the espressif esp32 board manager, accessiible through Arduino Board Manager. If you get include related errors, update the library and/or the include path of your IDE (PlatformIO or Arduino)

## Developed by
- Delmont Maria, Shiker Verma, Mo




