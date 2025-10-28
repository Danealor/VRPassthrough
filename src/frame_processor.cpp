#include "frame_processor.h"
#include "logger.h"
#include <chrono>

FrameProcessor::FrameProcessor() {
}

FrameProcessor::~FrameProcessor() {
    Shutdown();
}

bool FrameProcessor::Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                                int frameWidth, int frameHeight, int rotationDegrees,
                                DXGI_FORMAT swapchainFormat) {
    if (!device || !context) {
        LogError("Invalid D3D11 device or context");
        return false;
    }

    m_device = device;
    m_context = context;
    m_frameWidth = frameWidth;
    m_frameHeight = frameHeight;
    m_rotationDegrees = rotationDegrees;
    m_swapchainFormat = swapchainFormat;

    LogInfo("Initializing frame processor: %dx%d, rotation=%d°, swapchain format=%d",
            frameWidth, frameHeight, rotationDegrees, swapchainFormat);

    // Initialize WIC for MJPEG decoding
    HRESULT hr = CoCreateInstance(
        CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&m_wicFactory)
    );
    if (FAILED(hr)) {
        LogError("Failed to create WIC factory: 0x%08X", hr);
        return false;
    }
    LogInfo("WIC factory created for MJPEG decoding");

    if (!CreateTextures()) {
        LogError("Failed to create textures");
        return false;
    }

    if (!CreateShaders()) {
        LogError("Failed to create shaders");
        return false;
    }

    m_initialized = true;
    LogInfo("Frame processor initialized successfully");
    return true;
}

void FrameProcessor::Shutdown() {
    if (!m_initialized) return;

    // Release WIC factory
    if (m_wicFactory) {
        m_wicFactory->Release();
        m_wicFactory = nullptr;
    }

    // Release shader resources
    if (m_yuy2Shader) m_yuy2Shader->Release();
    if (m_rotationShader) m_rotationShader->Release();
    if (m_rotationConstants) m_rotationConstants->Release();

    // Release texture resources
    for (int i = 0; i < 2; i++) {
        if (m_stagingTextures[i]) m_stagingTextures[i]->Release();
        if (m_stagingSRVs[i]) m_stagingSRVs[i]->Release();
        if (m_rgbaTextures[i]) m_rgbaTextures[i]->Release();
        if (m_rgbaUAVs[i]) m_rgbaUAVs[i]->Release();
        if (m_rgbaSRVs[i]) m_rgbaSRVs[i]->Release();
    }

    m_initialized = false;
    LogInfo("Frame processor shut down");
}

bool FrameProcessor::CreateTextures() {
    // Create staging textures for YUY2 data upload
    // YUY2 format: 2 bytes per pixel (packed Y0UY1V format)
    D3D11_TEXTURE2D_DESC stagingDesc = {};
    stagingDesc.Width = m_frameWidth;
    stagingDesc.Height = m_frameHeight;
    stagingDesc.MipLevels = 1;
    stagingDesc.ArraySize = 1;
    stagingDesc.Format = DXGI_FORMAT_R8G8_UNORM;  // 2 bytes per pixel for YUY2
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.Usage = D3D11_USAGE_DYNAMIC;
    stagingDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    for (int i = 0; i < 2; i++) {
        HRESULT hr = m_device->CreateTexture2D(&stagingDesc, nullptr, &m_stagingTextures[i]);
        if (FAILED(hr)) {
            LogError("Failed to create staging texture %d: 0x%08X", i, hr);
            return false;
        }

        // Create SRV for staging texture
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = stagingDesc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        hr = m_device->CreateShaderResourceView(m_stagingTextures[i], &srvDesc, &m_stagingSRVs[i]);
        if (FAILED(hr)) {
            LogError("Failed to create staging SRV %d: 0x%08X", i, hr);
            return false;
        }
    }

    // Create BGRA output textures (Windows native format)
    // Note: Use non-SRGB format for UAV compatibility, will convert on copy to swapchain
    D3D11_TEXTURE2D_DESC rgbaDesc = {};
    rgbaDesc.Width = m_frameWidth;
    rgbaDesc.Height = m_frameHeight;
    rgbaDesc.MipLevels = 1;
    rgbaDesc.ArraySize = 1;
    rgbaDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;  // BGRA format (Windows native)
    rgbaDesc.SampleDesc.Count = 1;
    rgbaDesc.Usage = D3D11_USAGE_DEFAULT;
    rgbaDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;

    for (int i = 0; i < 2; i++) {
        HRESULT hr = m_device->CreateTexture2D(&rgbaDesc, nullptr, &m_rgbaTextures[i]);
        if (FAILED(hr)) {
            LogError("Failed to create RGBA texture %d: 0x%08X", i, hr);
            return false;
        }

        // Create UAV for compute shader output
        D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
        uavDesc.Format = rgbaDesc.Format;
        uavDesc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
        uavDesc.Texture2D.MipSlice = 0;

        hr = m_device->CreateUnorderedAccessView(m_rgbaTextures[i], &uavDesc, &m_rgbaUAVs[i]);
        if (FAILED(hr)) {
            LogError("Failed to create RGBA UAV %d: 0x%08X", i, hr);
            return false;
        }

        // Create SRV for rotation shader
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = rgbaDesc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        hr = m_device->CreateShaderResourceView(m_rgbaTextures[i], &srvDesc, &m_rgbaSRVs[i]);
        if (FAILED(hr)) {
            LogError("Failed to create RGBA SRV %d: 0x%08X", i, hr);
            return false;
        }
    }

    LogInfo("Created textures: staging and RGBA for both cameras");
    return true;
}

bool FrameProcessor::CreateShaders() {
    // Load compiled YUY2 shader
    FILE* file = nullptr;
    fopen_s(&file, "shaders/yuv_to_rgba.cso", "rb");
    if (!file) {
        LogError("Failed to open yuv_to_rgba.cso");
        return false;
    }

    fseek(file, 0, SEEK_END);
    size_t size = ftell(file);
    fseek(file, 0, SEEK_SET);

    std::vector<uint8_t> shaderCode(size);
    fread(shaderCode.data(), 1, size, file);
    fclose(file);

    HRESULT hr = m_device->CreateComputeShader(shaderCode.data(), size, nullptr, &m_yuy2Shader);
    if (FAILED(hr)) {
        LogError("Failed to create YUY2 compute shader: 0x%08X", hr);
        return false;
    }

    // Load compiled rotation shader
    fopen_s(&file, "shaders/rotate_texture.cso", "rb");
    if (!file) {
        LogError("Failed to open rotate_texture.cso");
        return false;
    }

    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);

    shaderCode.resize(size);
    fread(shaderCode.data(), 1, size, file);
    fclose(file);

    hr = m_device->CreateComputeShader(shaderCode.data(), size, nullptr, &m_rotationShader);
    if (FAILED(hr)) {
        LogError("Failed to create rotation compute shader: 0x%08X", hr);
        return false;
    }

    // Create constant buffer for rotation
    D3D11_BUFFER_DESC cbDesc = {};
    cbDesc.ByteWidth = 16;  // 1 int + padding
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    hr = m_device->CreateBuffer(&cbDesc, nullptr, &m_rotationConstants);
    if (FAILED(hr)) {
        LogError("Failed to create rotation constant buffer: 0x%08X", hr);
        return false;
    }

    LogInfo("Created compute shaders: YUY2 conversion and rotation (YUY2 size=%zu, Rotation size=%zu bytes)",
            shaderCode.size(), size);
    return true;
}

void FrameProcessor::OnFrameReceived(int cameraIndex, uint8_t* frameData,
                                     int width, int height, int stride, size_t bufferSize,
                                     const std::string& format) {
    if (cameraIndex < 0 || cameraIndex >= 2) return;

    // Get current timestamp
    auto now = std::chrono::high_resolution_clock::now();
    double timestamp = std::chrono::duration<double>(now.time_since_epoch()).count();

    // Store frame data in buffer
    std::lock_guard<std::mutex> lock(m_frameMutex[cameraIndex]);

    // Use the actual buffer size from DirectShow
    // For MJPEG: compressed size (~50-400KB)
    // For YUY2: stride * height (uncompressed)
    m_frames[cameraIndex].data.resize(bufferSize);
    memcpy(m_frames[cameraIndex].data.data(), frameData, bufferSize);
    m_frames[cameraIndex].width = width;
    m_frames[cameraIndex].height = height;
    m_frames[cameraIndex].stride = stride;
    m_frames[cameraIndex].format = format;
    m_frames[cameraIndex].timestamp = timestamp;
    m_frames[cameraIndex].ready = true;

    m_frameCount[cameraIndex]++;

    // Log first few frames for debugging
    if (m_frameCount[cameraIndex] <= 3) {
        LogInfo("Camera %d received frame %d: %dx%d, %zu bytes, format=%s",
                cameraIndex, m_frameCount[cameraIndex],
                width, height, bufferSize, format.c_str());
    }
}

void FrameProcessor::OnCameraDisconnected(int cameraIndex) {
    LogWarning("Camera %d disconnected", cameraIndex);

    std::lock_guard<std::mutex> lock(m_frameMutex[cameraIndex]);
    m_frames[cameraIndex].ready = false;
}

bool FrameProcessor::UploadFrameData(int cameraIndex) {
    if (cameraIndex < 0 || cameraIndex >= 2) return false;

    std::lock_guard<std::mutex> lock(m_frameMutex[cameraIndex]);

    if (!m_frames[cameraIndex].ready) {
        static int noFrameCount[2] = {0, 0};
        noFrameCount[cameraIndex]++;
        if (noFrameCount[cameraIndex] <= 5) {
            LogWarning("Camera %d: No frame ready (count: %d)", cameraIndex, noFrameCount[cameraIndex]);
        }
        return false;
    }

    CameraFrame& frame = m_frames[cameraIndex];

    static int uploadCount[2] = {0, 0};
    uploadCount[cameraIndex]++;
    if (uploadCount[cameraIndex] <= 3) {
        LogInfo("Camera %d: Uploading frame %d (format: %s, size: %dx%d, %zu bytes)",
                cameraIndex, uploadCount[cameraIndex], frame.format.c_str(),
                frame.width, frame.height, frame.data.size());
    }

    bool success = false;

    // Handle MJPEG format - decode directly to RGBA
    if (frame.format == "MJPEG") {
        success = DecodeMJPEG(cameraIndex, frame.data.data(), frame.data.size());
    }
    // Handle YUY2 format - upload to staging texture for compute shader
    else if (frame.format == "YUY2") {
        if (uploadCount[cameraIndex] <= 3) {
            // Sample some pixel values for debugging
            LogInfo("Camera %d: Frame %d sample YUY2 values: [0]=%d [100]=%d [1000]=%d",
                   cameraIndex, uploadCount[cameraIndex],
                   frame.data[0], frame.data[100], frame.data[1000]);
        }

        // Map staging texture and upload YUY2 data
        D3D11_MAPPED_SUBRESOURCE mapped;
        HRESULT hr = m_context->Map(m_stagingTextures[cameraIndex], 0,
                                    D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(hr)) {
            LogError("Failed to map staging texture %d: 0x%08X", cameraIndex, hr);
            return false;
        }

        // Copy YUY2 data row by row
        uint8_t* dst = (uint8_t*)mapped.pData;
        uint8_t* src = frame.data.data();

        for (int y = 0; y < frame.height; y++) {
            memcpy(dst, src, frame.width * 2);  // YUY2 is 2 bytes per pixel
            dst += mapped.RowPitch;
            src += frame.stride;
        }

        m_context->Unmap(m_stagingTextures[cameraIndex], 0);
        success = true;
    }
    else {
        if (uploadCount[cameraIndex] <= 3) {
            LogError("Camera %d: Unknown format '%s'", cameraIndex, frame.format.c_str());
        }
        return false;
    }

    if (success) {
        m_lastFrameTime[cameraIndex] = frame.timestamp;
    }

    return success;
}

void FrameProcessor::ConvertYUY2ToRGBA(int cameraIndex) {
    if (cameraIndex < 0 || cameraIndex >= 2) return;

    static int convertCount[2] = {0, 0};
    convertCount[cameraIndex]++;
    if (convertCount[cameraIndex] <= 3) {
        LogInfo("Camera %d: Running YUY2→RGBA compute shader (dispatch #%d)",
               cameraIndex, convertCount[cameraIndex]);
    }

    // Set YUY2 conversion shader
    m_context->CSSetShader(m_yuy2Shader, nullptr, 0);

    // Set input and output
    m_context->CSSetShaderResources(0, 1, &m_stagingSRVs[cameraIndex]);
    m_context->CSSetUnorderedAccessViews(0, 1, &m_rgbaUAVs[cameraIndex], nullptr);

    // Dispatch compute shader (8x8 thread groups)
    UINT groupsX = (m_frameWidth + 7) / 8;
    UINT groupsY = (m_frameHeight + 7) / 8;
    m_context->Dispatch(groupsX, groupsY, 1);

    if (convertCount[cameraIndex] <= 3) {
        LogInfo("Camera %d: Dispatched %dx%d thread groups", cameraIndex, groupsX, groupsY);
    }

    // Unbind resources
    ID3D11ShaderResourceView* nullSRV = nullptr;
    ID3D11UnorderedAccessView* nullUAV = nullptr;
    m_context->CSSetShaderResources(0, 1, &nullSRV);
    m_context->CSSetUnorderedAccessViews(0, 1, &nullUAV, nullptr);
}

void FrameProcessor::ApplyRotation(int cameraIndex) {
    if (cameraIndex < 0 || cameraIndex >= 2) return;
    if (m_rotationDegrees == 0) return;  // No rotation needed

    // Update rotation constant buffer
    D3D11_MAPPED_SUBRESOURCE mapped;
    HRESULT hr = m_context->Map(m_rotationConstants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (SUCCEEDED(hr)) {
        int* rotation = (int*)mapped.pData;
        *rotation = m_rotationDegrees;
        m_context->Unmap(m_rotationConstants, 0);
    }

    // Set rotation shader
    m_context->CSSetShader(m_rotationShader, nullptr, 0);
    m_context->CSSetConstantBuffers(0, 1, &m_rotationConstants);

    // For rotation, we'd need a temp texture to read from and write to the same texture
    // For simplicity, rotation will be done in the copy step
    // This is a placeholder for now
}

void FrameProcessor::CopyToSwapchain(int cameraIndex, ID3D11Texture2D* swapchainTexture) {
    if (cameraIndex < 0 || cameraIndex >= 2) return;
    if (!swapchainTexture) return;

    static int copyCount[2] = {0, 0};
    copyCount[cameraIndex]++;
    if (copyCount[cameraIndex] <= 3) {
        LogInfo("Camera %d: Copying RGBA to eye texture (copy #%d, src=%p, dst=%p)",
               cameraIndex, copyCount[cameraIndex], m_rgbaTextures[cameraIndex], swapchainTexture);
        LogWarning("Camera %d: Size mismatch! Camera is %dx%d but eye is larger (will copy to corner)",
                   cameraIndex, m_frameWidth, m_frameHeight);
    }

    // CopyResource requires same size, so use CopySubresourceRegion instead
    // This will copy the camera texture to the top-left corner of the eye texture
    D3D11_BOX srcBox;
    srcBox.left = 0;
    srcBox.top = 0;
    srcBox.front = 0;
    srcBox.right = m_frameWidth;
    srcBox.bottom = m_frameHeight;
    srcBox.back = 1;

    m_context->CopySubresourceRegion(swapchainTexture, 0, 0, 0, 0,
                                     m_rgbaTextures[cameraIndex], 0, &srcBox);

    if (copyCount[cameraIndex] <= 3) {
        LogInfo("Camera %d: Copied %dx%d to top-left corner", cameraIndex, m_frameWidth, m_frameHeight);
    }
}

void FrameProcessor::RenderToSwapchain(ID3D11Texture2D* leftEyeTexture,
                                      ID3D11Texture2D* rightEyeTexture) {
    if (!m_initialized) {
        static bool warned = false;
        if (!warned) {
            LogWarning("RenderToSwapchain called but processor not initialized");
            warned = true;
        }
        return;
    }

    static int renderCount = 0;
    renderCount++;

    // Log first few renders
    if (renderCount <= 3) {
        LogDebug("RenderToSwapchain call #%d (left=%p, right=%p)",
                 renderCount, leftEyeTexture, rightEyeTexture);
    }

    // Process camera 0 (left eye)
    bool leftUploaded = UploadFrameData(0);
    if (renderCount <= 3) {
        LogDebug("Camera 0 upload: %s", leftUploaded ? "success" : "failed/not ready");
    }

    if (leftUploaded) {
        ConvertYUY2ToRGBA(0);
        if (m_rotationDegrees != 0) {
            ApplyRotation(0);
        }
        CopyToSwapchain(0, leftEyeTexture);
    }

    // Process camera 1 (right eye)
    bool rightUploaded = UploadFrameData(1);
    if (renderCount <= 3) {
        LogDebug("Camera 1 upload: %s", rightUploaded ? "success" : "failed/not ready");
    }

    if (rightUploaded) {
        ConvertYUY2ToRGBA(1);
        if (m_rotationDegrees != 0) {
            ApplyRotation(1);
        }
        CopyToSwapchain(1, rightEyeTexture);
    }
}

void FrameProcessor::GetStats(int& camera0Frames, int& camera1Frames,
                              double& camera0Latency, double& camera1Latency) {
    auto now = std::chrono::high_resolution_clock::now();
    double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();

    camera0Frames = m_frameCount[0];
    camera1Frames = m_frameCount[1];
    camera0Latency = currentTime - m_lastFrameTime[0];
    camera1Latency = currentTime - m_lastFrameTime[1];
}

ID3D11ShaderResourceView* FrameProcessor::GetCameraTextureSRV(int cameraIndex) {
    if (cameraIndex < 0 || cameraIndex >= 2) return nullptr;
    return m_rgbaSRVs[cameraIndex];
}

bool FrameProcessor::NeedsYUY2Conversion(int cameraIndex) {
    if (cameraIndex < 0 || cameraIndex >= 2) return false;

    std::lock_guard<std::mutex> lock(m_frameMutex[cameraIndex]);
    // Only YUY2 format needs conversion, MJPEG is already decoded to RGBA
    return (m_frames[cameraIndex].format == "YUY2");
}

bool FrameProcessor::DecodeMJPEG(int cameraIndex, const uint8_t* jpegData, size_t jpegSize) {
    if (cameraIndex < 0 || cameraIndex >= 2) return false;
    if (!m_wicFactory || !jpegData || jpegSize == 0) return false;

    static int decodeCount[2] = {0, 0};
    decodeCount[cameraIndex]++;

    // Create stream from JPEG data
    IWICStream* stream = nullptr;
    HRESULT hr = m_wicFactory->CreateStream(&stream);
    if (FAILED(hr)) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to create WIC stream: 0x%08X", cameraIndex, hr);
        }
        return false;
    }

    hr = stream->InitializeFromMemory(const_cast<uint8_t*>(jpegData), static_cast<DWORD>(jpegSize));
    if (FAILED(hr)) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to initialize stream from memory: 0x%08X", cameraIndex, hr);
        }
        stream->Release();
        return false;
    }

    // Create decoder
    IWICBitmapDecoder* decoder = nullptr;
    hr = m_wicFactory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to create JPEG decoder: 0x%08X", cameraIndex, hr);
        }
        stream->Release();
        return false;
    }

    // Get first frame
    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to get frame from decoder: 0x%08X", cameraIndex, hr);
        }
        decoder->Release();
        stream->Release();
        return false;
    }

    // Convert to BGRA format (Windows native 32-bit format)
    IWICFormatConverter* converter = nullptr;
    hr = m_wicFactory->CreateFormatConverter(&converter);
    if (FAILED(hr)) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to create format converter: 0x%08X", cameraIndex, hr);
        }
        frame->Release();
        decoder->Release();
        stream->Release();
        return false;
    }

    hr = converter->Initialize(
        frame,
        GUID_WICPixelFormat32bppBGRA,  // Use BGRA (Windows native format)
        WICBitmapDitherTypeNone,
        nullptr,
        0.0,
        WICBitmapPaletteTypeMedianCut
    );
    if (FAILED(hr)) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to initialize format converter: 0x%08X", cameraIndex, hr);
        }
        converter->Release();
        frame->Release();
        decoder->Release();
        stream->Release();
        return false;
    }

    // Copy pixels to BGRA texture
    UINT width = 0, height = 0;
    converter->GetSize(&width, &height);

    if ((int)width != m_frameWidth || (int)height != m_frameHeight) {
        if (decodeCount[cameraIndex] <= 3) {
            LogWarning("Camera %d: JPEG size mismatch: expected %dx%d, got %dx%d",
                      cameraIndex, m_frameWidth, m_frameHeight, width, height);
        }
    }

    // Decode JPEG to CPU buffer, then upload to GPU
    // Calculate stride with proper alignment (WIC requires 4-byte alignment minimum)
    UINT stride = width * 4;  // BGRA = 4 bytes per pixel
    // D3D11 textures work best with alignment, but since we're using 4 bytes per pixel
    // at 1920 width, stride = 7680 which is already well-aligned

    size_t expectedSize = (size_t)stride * height;

    if (decodeCount[cameraIndex] <= 3) {
        LogInfo("Camera %d: Allocating %zu bytes for %dx%d BGRA buffer (stride=%u)",
               cameraIndex, expectedSize, width, height, stride);
    }

    std::vector<uint8_t> pixelBuffer;
    try {
        pixelBuffer.resize(expectedSize);
    } catch (const std::exception& e) {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to allocate pixel buffer: %s", cameraIndex, e.what());
        }
        converter->Release();
        frame->Release();
        decoder->Release();
        stream->Release();
        return false;
    }

    hr = converter->CopyPixels(nullptr, stride, (UINT)pixelBuffer.size(), pixelBuffer.data());

    if (SUCCEEDED(hr)) {
        // Upload to GPU texture
        m_context->UpdateSubresource(m_rgbaTextures[cameraIndex], 0, nullptr,
                                     pixelBuffer.data(), stride, 0);

        if (decodeCount[cameraIndex] <= 3) {
            LogInfo("Camera %d: Decoded MJPEG frame #%d (%dx%d, %zu bytes compressed → %zu bytes BGRA)",
                   cameraIndex, decodeCount[cameraIndex], width, height, jpegSize, pixelBuffer.size());
        }
    } else {
        if (decodeCount[cameraIndex] <= 3) {
            LogError("Camera %d: Failed to decode JPEG pixels: 0x%08X", cameraIndex, hr);
        }
    }

    // Cleanup
    converter->Release();
    frame->Release();
    decoder->Release();
    stream->Release();

    return SUCCEEDED(hr);
}
