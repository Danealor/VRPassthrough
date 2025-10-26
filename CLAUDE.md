# Comprehensive Project Summary: Werewolf Costume VR Passthrough System

## Project Goal
Create an augmented reality vision system for a werewolf Halloween costume using VR passthrough technology to overcome the severely limited field of view from small eye holes.

---

## Hardware & Software Components

### Final Hardware Setup
- **Display**: Bigscreen Beyond 2e VR headset (base station tracked, not inside-out as initially discussed)
- **Cameras**: 2x ELP CC01 USB cameras
  - 1920x1080 resolution
  - 50fps (MJPEG/YUY2 formats)
  - 100° field of view with no distortion
  - IMX291 sensor (0.01 lux low-light capability)
  - UVC compliant
  - Fixed focus (not autofocus)
- **Computer**: Windows gaming laptop (worn in backpack)
- **Camera Settings Tool**: AMCap for adjusting YUY2/MJPEG format settings

### Software Stack
- **Unity** with custom Universal Render Pipeline (URP) implementation
- **SteamVR** for VR headset integration
- **Custom Scripts**: `CameraPassthroughFeature.cs` (URP renderer feature)
- **Custom Shader**: Stereo camera passthrough shader

---

## Evolution of Approach

### Initial Optical Solutions (Abandoned)
1. **Fresnel lens sheets** - Rejected due to reversed optics (would make distant objects smaller/blurrier)
2. **Binoculars/periscope systems** - Too complex and bulky
3. **Wide-angle peephole lenses** - Limited effectiveness
4. **Mirror-based relay systems** - Impractical for costume integration

### Final VR Passthrough Solution
The breakthrough was realizing the user already owned a Bigscreen Beyond 2e headset, enabling a sophisticated camera-to-display passthrough system rather than relying on passive optics.

---

## Key Technical Decisions

### Camera Selection Process
- **Rejected H.264 compression**: Too much latency (50-100ms+) for real-time VR
- **Chose MJPEG/YUY2**: Low latency (~1-5ms), frame-independent compression
- **50fps over 90fps**: Prioritized latency and bandwidth over frame rate
- **Fixed focus over autofocus**: Eliminates focus hunting delays and processing overhead
- **100° FOV**: Matches typical VR headset field of view (not 180° fisheye which would create distortion)

### Platform Choice
- **Windows over Mac**: Better SteamVR support, VR development tools, and USB camera compatibility
- **Battery solution**: External battery pack or AC power station for extended runtime

---

## Major Problems & Solutions

### Problem 1: Camera Initialization Failure on Laptop
**Issue**: "Could not start graph" and "Could not pause pControl" DirectShow errors. Cameras detected but showing 16x16 resolution instead of 1920x1080.

**Root Cause**: USB bandwidth limitation - both cameras connected to ports sharing the same internal USB hub/controller on the laptop.

**Solution**: Connected cameras to ports on opposite sides of the laptop, which used separate USB controllers. This resolved the DirectShow errors completely.

**Key Learning**: Laptop USB topology differs from desktop computers. Gaming laptops often share USB controllers across multiple ports to save cost/space, whereas the main computer had independent controllers.

### Problem 2: Laptop Sleep When Lid Closed
**Issue**: User needed laptop to keep running with lid closed (laptop in backpack while wearing costume).

**Initial Challenge**: Standard Windows Power Options didn't show "lid close behavior" settings (likely because VR headset was detected as external display).

**Solution**: Used Windows-MCP PowerShell tools to directly configure power settings:
```powershell
powercfg /setacvalueindex SCHEME_CURRENT 4f971e89-eeee-4d0c-86af-bb2ac64ebfa4 5ca83367-6e45-459f-a27b-476b1d01c936 0
powercfg /setdcvalueindex SCHEME_CURRENT 4f971e89-eeee-4d0c-86af-bb2ac64ebfa4 5ca83367-6e45-459f-a27b-476b1d01c936 0
powercfg /setactive SCHEME_CURRENT
```

**Result**: Laptop now stays awake when lid is closed, both on battery and plugged in.

### Problem 3: Camera Settings Persistence
**Question**: Do AMCap camera settings persist across applications?

**Answer**: Yes - AMCap saves settings to the camera's driver configuration in Windows, which persists across reboots and applications. However, some applications (like Unity) may programmatically override settings. Recommended configuration: YUY2 format at 1080p@50fps for lowest latency.

---

## Physical Integration Challenges

### Camera Mounting Concept
The user wanted to integrate cameras into the costume's existing eye structure using glass/acrylic cabochons to create realistic werewolf eyes while maintaining camera functionality.

**Initial Ideas**:
- Drilling through cabochons to push camera lens through
- Using flat glass cabochons

**Recommended Approach**:
- **Don't drill** - creates optical distortion, structural risks, FOV loss
- Use **clear acrylic dome cabochons** (30-40mm diameter)
- Mount camera behind dome
- Paint **iris ring** around edge (leaving center clear for camera)
- Creates realistic eye appearance with pupil (camera) surrounded by iris (painted ring)

---

## Technical Specifications Achieved

### Camera Capabilities
- **Resolution**: 1920x1080 per eye
- **Frame Rate**: 50fps (sufficient for VR, though Beyond supports 75Hz)
- **Latency**: MJPEG compression provides ~1-5ms decode latency
- **Field of View**: 100° matches VR headset FOV
- **Low Light**: 0.01 lux capability works in dim costume interior

### System Architecture
- **Stereo video capture**: Two independent USB 3.0 camera streams
- **URP rendering**: Custom renderer feature for efficient passthrough
- **Eye-specific rendering**: Left camera → left eye, right camera → right eye
- **Real-time processing**: Minimal latency pipeline for natural head movement

---

## Outstanding Work/Future Considerations

1. **Physical mounting** of cameras in costume eye positions (~65mm interpupillary distance)
2. **Aesthetic integration** using painted acrylic domes for realistic werewolf eyes
3. **Thermal management** when laptop is in closed backpack during extended use
4. **Cable management** between cameras, laptop, and VR headset
5. **Potential use of eye tracking** (Beyond 2e feature) for future enhancements

---

## Key Insights & Best Practices

1. **USB topology matters**: Test camera placement on different physical USB ports, especially on laptops
2. **Latency over framerate**: For VR passthrough, consistent low latency is more important than high framerate
3. **Format choice**: YUY2 (uncompressed) or MJPEG over H.264 for real-time applications
4. **Fixed focus**: Better for VR than autofocus due to consistency and lower processing overhead
5. **Power management**: External displays can hide power settings; use command-line tools when GUI options unavailable
6. **Camera settings persistence**: System-level camera configuration (via AMCap) carries across applications

---

This project demonstrates a sophisticated integration of VR technology, computer vision, and costume design to solve a practical visibility problem with an elegant technical solution.