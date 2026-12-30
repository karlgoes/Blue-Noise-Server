# Blue-Noise-Server

Qt desktop application · **Version 0.1.0**

BlueNoiseDetector displays live microphone and motion data from the [Blue-Noise-Detector firmware](https://github.com/karlgoes/Blue-Noise-Detector/tree/v0.1.0) and opens recorded time series CSV files for analysis.

## Changes in 0.1.0

- **Device Scan** lists nearby BLE devices with their names, MAC addresses and signal strength. Double-click a row to fill in the connection fields.
- **Time series** and **Frequency Spectrum (FFT)** switch the sensor output and update the main and Analysis plots. Stop CSV recording before switching to FFT.
- **Frequency Spectrum** displays 0–16,000 Hz, peak frequency, dBFS and a per-frequency Max Hold trace. If a fragment is missing, the plot keeps the last complete frame and reports packet loss.
- **Analysis** adds live two-second sweeps. Each sweep replaces the current waveform, while Max Hold retains the highest signed value at each time position across sweeps.
- **CSV navigation** adds pointer-centered wheel zoom from one second to 15 minutes. Drag to pan all plots together. Dense plots retain the minimum and maximum in each pixel column to speed up rendering.
- **IMU Status** opens a non-modal 3D view with roll, pitch, relative yaw, acceleration and angular velocity. Use **Calibrate gyro** while stationary and **Zero Yaw** to reset the reference heading.

## Quick start

1. Click **Device Scan**, double-click **XIAO-PDM-IMU**, then click **Scan** to connect.
2. Select **Time series** for sensor readings, CSV recording or **IMU Status**. In **Analysis**, choose **Open CSV** or **Start Live**.
3. Select **Frequency Spectrum (FFT)** for microphone analysis. The cyan line shows the current spectrum and the amber line shows Max Hold. Click **Reset Hold** to start a new peak history.

IMU updates pause in FFT mode. Yaw is relative and can drift because the six-axis sensor has no magnetic heading reference.

## Build on Windows

Open [CMakeLists.txt](CMakeLists.txt) in Qt Creator. Select a 64-bit MSVC desktop kit with Qt Widgets, Bluetooth and Concurrent. Build the Release configuration. The project requires CMake 3.21 or newer and Qt 6.5 or newer. Version 0.1.0 was built with Qt 6.10.1 and MSVC 2022.

To run outside Qt Creator, open the matching Qt command prompt in the Release directory and run `windeployqt --release BlueNoiseDetector.exe`. Keep the deployed DLLs and plugin folders beside the executable.
