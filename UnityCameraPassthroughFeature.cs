using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
using System.Collections;

/// <summary>
/// Camera rotation options (90-degree increments)
/// </summary>
public enum CameraRotation
{
    Rotate0 = 0,
    Rotate90 = 1,
    Rotate180 = 2,
    Rotate270 = 3
}

/// <summary>
/// URP Camera Passthrough Renderer Feature
/// Uses the working temp RT pattern to display webcam feeds
/// </summary>
public class CameraPassthroughFeature : ScriptableRendererFeature
{
    public static MonoBehaviour helperInstance = null;
    
    [System.Serializable]
    public class Settings
    {
        [Header("Camera Detection")]
        public string cameraNameFilter = "3.0 USB Camera";
        public string leftCameraName = "";
        public string rightCameraName = "";
        public bool useIndices = false;
        public int leftCameraIndex = 0;
        public int rightCameraIndex = 1;

        [Header("Camera Settings")]
        public int resolutionWidth = 1920;
        public int resolutionHeight = 1080;
        public int targetFPS = 50;

        [Header("Rotation")]
        [Tooltip("Rotate camera feed (0, 90, 180, or 270 degrees)")]
        public CameraRotation rotation = CameraRotation.Rotate180;

        [Header("Rendering")]
        public Material passthroughMaterial = null;
        public RenderPassEvent renderPassEvent = RenderPassEvent.AfterRenderingOpaques;
        
        [Header("Troubleshooting")]
        [Tooltip("If cameras fail to start, try lower resolution")]
        public bool useFallbackResolution = false;
        public int fallbackWidth = 1280;
        public int fallbackHeight = 720;
        public int fallbackFPS = 30;
    }

    public Settings settings = new Settings();
    private CameraPassthroughPass passthroughPass;

    // Webcam textures - need to be at feature level so they persist
    private WebCamTexture leftCameraTexture;
    private WebCamTexture rightCameraTexture;
    private bool isInitialized = false;
    private bool initializationAttempted = false;
    private float lastInitAttemptTime = 0f;

    // Monitoring
    private int lastFrameEnqueued = 0;

    private MonoBehaviour coroutineRunner;

    public override void Create()
    {
        // Reset state on create to ensure fresh initialization
        isInitialized = false;
        initializationAttempted = false;
        leftCameraTexture = null;
        rightCameraTexture = null;

        passthroughPass = new CameraPassthroughPass(settings, this);
    }
    
    public void SetCoroutineRunner(MonoBehaviour runner)
    {
        coroutineRunner = runner;
    }

    public override void SetupRenderPasses(ScriptableRenderer renderer, in RenderingData renderingData)
    {
        // Set up coroutine runner if we have one
        if (coroutineRunner == null && helperInstance != null)
        {
            coroutineRunner = helperInstance;
            Debug.Log("CameraPassthroughFeature: Found helper instance!");
        }
        
        // This is called before AddRenderPasses - good place to check initialization
        if (!isInitialized)
        {
            InitializeCameras();
        }

        // KEEP ALIVE: Access the textures to prevent Unity from auto-stopping them
        if (isInitialized && leftCameraTexture != null && rightCameraTexture != null)
        {
            // Just accessing the texture data keeps it alive
            // We don't need to do anything with it, just touch it
            var _ = leftCameraTexture.didUpdateThisFrame;
            var __ = rightCameraTexture.didUpdateThisFrame;
        }
    }

    void InitializeCameras()
    {
        // Prevent rapid re-attempts
        if (initializationAttempted && Time.time - lastInitAttemptTime < 2.0f)
            return;

        initializationAttempted = true;
        lastInitAttemptTime = Time.time;

        Debug.Log("Initializing camera passthrough...");

        // If we have a coroutine runner, use it
        if (coroutineRunner != null)
        {
            Debug.Log("Starting camera initialization coroutine...");
            coroutineRunner.StartCoroutine(InitializeCamerasCoroutine());
        }
        else
        {
            Debug.LogError("No coroutine runner set! Add CameraPassthroughHelper component to any GameObject in your scene.");
            Debug.LogError("Without the helper, cameras cannot initialize properly.");
            initializationAttempted = false;
        }
    }

    System.Collections.IEnumerator InitializeCamerasCoroutine()
    {
        WebCamDevice[] devices = WebCamTexture.devices;

        if (devices.Length < 2)
        {
            Debug.LogWarning($"Not enough cameras! Found {devices.Length}, need 2. Will retry...");
            initializationAttempted = false;
            yield break;
        }

        // Log all available cameras for debugging
        Debug.Log($"Found {devices.Length} camera devices:");
        for (int i = 0; i < devices.Length; i++)
        {
            Debug.Log($"  [{i}] {devices[i].name}");
        }

        WebCamDevice? leftDevice = null;
        WebCamDevice? rightDevice = null;

        // Detection logic
        if (!string.IsNullOrEmpty(settings.leftCameraName) && !string.IsNullOrEmpty(settings.rightCameraName))
        {
            foreach (var device in devices)
            {
                if (device.name == settings.leftCameraName)
                    leftDevice = device;
                else if (device.name == settings.rightCameraName)
                    rightDevice = device;
            }
        }
        else if (settings.useIndices)
        {
            if (settings.leftCameraIndex < devices.Length && settings.rightCameraIndex < devices.Length)
            {
                leftDevice = devices[settings.leftCameraIndex];
                rightDevice = devices[settings.rightCameraIndex];
            }
        }
        else
        {
            var matchingCameras = new System.Collections.Generic.List<WebCamDevice>();
            foreach (var device in devices)
            {
                if (device.name.Contains(settings.cameraNameFilter))
                    matchingCameras.Add(device);
            }

            if (matchingCameras.Count >= 2)
            {
                leftDevice = matchingCameras[0];
                rightDevice = matchingCameras[1];
            }
            else
            {
                Debug.LogWarning($"Only found {matchingCameras.Count} cameras matching '{settings.cameraNameFilter}'. Will retry...");
                initializationAttempted = false;
                yield break;
            }
        }

        if (!leftDevice.HasValue || !rightDevice.HasValue)
        {
            Debug.LogWarning("Could not identify both cameras! Will retry...");
            initializationAttempted = false;
            yield break;
        }

        // Use fallback settings if enabled
        int width = settings.useFallbackResolution ? settings.fallbackWidth : settings.resolutionWidth;
        int height = settings.useFallbackResolution ? settings.fallbackHeight : settings.resolutionHeight;
        int fps = settings.useFallbackResolution ? settings.fallbackFPS : settings.targetFPS;

        Debug.Log($"Attempting to create cameras with resolution: {width}x{height}@{fps}fps");

        // Create and start LEFT camera first
        Debug.Log($"Creating left camera: {leftDevice.Value.name}");
        leftCameraTexture = new WebCamTexture(leftDevice.Value.name, width, height, fps);
        
        Debug.Log($"Starting left camera...");
        leftCameraTexture.Play();
        
        // Wait 3 seconds for camera to fully initialize
        Debug.Log("Waiting 3 seconds for left camera to start...");
        yield return new WaitForSeconds(3.0f);
        
        if (!leftCameraTexture.isPlaying || leftCameraTexture.width == 16)
        {
            Debug.LogError($"Left camera failed to start! isPlaying={leftCameraTexture.isPlaying}, resolution={leftCameraTexture.width}x{leftCameraTexture.height}");
            leftCameraTexture.Stop();
            leftCameraTexture = null;
            initializationAttempted = false;
            yield break;
        }
        
        Debug.Log($"Left camera started successfully! Actual resolution: {leftCameraTexture.width}x{leftCameraTexture.height}");
        
        // Wait 2 more seconds before starting right camera
        Debug.Log("Waiting 2 more seconds before starting right camera...");
        yield return new WaitForSeconds(2.0f);
        
        // Create and start RIGHT camera
        Debug.Log($"Creating right camera: {rightDevice.Value.name}");
        rightCameraTexture = new WebCamTexture(rightDevice.Value.name, width, height, fps);
        
        Debug.Log($"Starting right camera...");
        rightCameraTexture.Play();
        
        // Wait 3 seconds for camera to fully initialize
        Debug.Log("Waiting 3 seconds for right camera to start...");
        yield return new WaitForSeconds(3.0f);
        
        if (!rightCameraTexture.isPlaying || rightCameraTexture.width == 16)
        {
            Debug.LogError($"Right camera failed to start! isPlaying={rightCameraTexture.isPlaying}, resolution={rightCameraTexture.width}x{rightCameraTexture.height}");
            leftCameraTexture.Stop();
            leftCameraTexture = null;
            rightCameraTexture.Stop();
            rightCameraTexture = null;
            initializationAttempted = false;
            yield break;
        }
        
        Debug.Log($"Right camera started successfully! Actual resolution: {rightCameraTexture.width}x{rightCameraTexture.height}");

        isInitialized = true;
        Debug.Log($"========== CAMERA PASSTHROUGH FULLY INITIALIZED! ==========");
    }

    public override void AddRenderPasses(ScriptableRenderer renderer, ref RenderingData renderingData)
    {
        // Try to initialize cameras if not done yet
        if (!isInitialized)
        {
            InitializeCameras();
        }

        if (!isInitialized)
        {
            if (Time.frameCount % 300 == 0) // Every ~5 seconds
                Debug.LogWarning("AddRenderPasses: Not initialized");
            return;
        }

        if (settings.passthroughMaterial == null)
        {
            Debug.LogError("AddRenderPasses: Material is null!");
            return;
        }

        if (leftCameraTexture == null || rightCameraTexture == null)
        {
            Debug.LogError("AddRenderPasses: Camera textures are null!");
            return;
        }

        // AUTO-RESTART: If cameras stopped, restart them
        if (!leftCameraTexture.isPlaying || !rightCameraTexture.isPlaying)
        {
            // Log when we need to restart
            if (!leftCameraTexture.isPlaying)
            {
                Debug.LogWarning("Left camera stopped, restarting...");
                leftCameraTexture.Play();
            }

            if (!rightCameraTexture.isPlaying)
            {
                Debug.LogWarning("Right camera stopped, restarting...");
                rightCameraTexture.Play();
            }

            // Give them a frame to start
            return;
        }

        // Monitor: Log if we haven't enqueued in a while
        if (Time.frameCount - lastFrameEnqueued > 300 && lastFrameEnqueued > 0)
        {
            Debug.LogWarning($"Pass wasn't enqueued for {Time.frameCount - lastFrameEnqueued} frames!");
        }

        lastFrameEnqueued = Time.frameCount;
        renderer.EnqueuePass(passthroughPass);
    }

    // Accessors for the pass to get camera textures
    public WebCamTexture GetLeftCamera() => leftCameraTexture;
    public WebCamTexture GetRightCamera() => rightCameraTexture;

    protected override void Dispose(bool disposing)
    {
        if (leftCameraTexture != null)
        {
            leftCameraTexture.Stop();
            leftCameraTexture = null;
        }

        if (rightCameraTexture != null)
        {
            rightCameraTexture.Stop();
            rightCameraTexture = null;
        }
    }

    class CameraPassthroughPass : ScriptableRenderPass
    {
        private Settings settings;
        private CameraPassthroughFeature feature;
        private bool useLeftCamera = true;
        private float lastDebugTime = 0f;

        public CameraPassthroughPass(Settings settings, CameraPassthroughFeature feature)
        {
            this.settings = settings;
            this.feature = feature;
            this.renderPassEvent = settings.renderPassEvent;
        }

        public override void Execute(ScriptableRenderContext context, ref RenderingData renderingData)
        {
            if (settings.passthroughMaterial == null)
            {
                Debug.LogError("Passthrough material is null!");
                return;
            }

            // Get camera textures from the feature
            WebCamTexture leftCameraTexture = feature.GetLeftCamera();
            WebCamTexture rightCameraTexture = feature.GetRightCamera();

            if (leftCameraTexture == null || rightCameraTexture == null)
            {
                Debug.LogError("Camera textures became null!");
                return;
            }

            // Toggle between cameras (for stereo rendering)
            WebCamTexture cameraToUse = useLeftCamera ? leftCameraTexture : rightCameraTexture;
            string eyeName = useLeftCamera ? "LEFT" : "RIGHT";
            useLeftCamera = !useLeftCamera;

            // Debug log periodically (every 5 seconds)
            if (Time.time - lastDebugTime >= 5.0f)
            {
                lastDebugTime = Time.time;
                Debug.Log($"Camera passthrough active - {eyeName} eye");
            }

            try
            {
                CommandBuffer cmd = CommandBufferPool.Get("Camera Passthrough");

                // Get the camera color target
                RTHandle cameraTarget = renderingData.cameraData.renderer.cameraColorTargetHandle;

                if (cameraTarget == null)
                {
                    Debug.LogError("Camera target is null!");
                    CommandBufferPool.Release(cmd);
                    return;
                }

                // Get descriptor for temp texture
                RenderTextureDescriptor descriptor = renderingData.cameraData.cameraTargetDescriptor;
                descriptor.depthBufferBits = 0;

                // Create temp render texture
                RenderTexture tempRT = RenderTexture.GetTemporary(descriptor);

                if (tempRT == null)
                {
                    Debug.LogError("Failed to get temporary render texture!");
                    CommandBufferPool.Release(cmd);
                    return;
                }

                // Set rotation on material (0, 1, 2, 3 for 0°, 90°, 180°, 270°)
                settings.passthroughMaterial.SetInt("_Rotation", (int)settings.rotation);

                // THE WORKING PATTERN:
                // Blit: webcam → temp (with passthrough material)
                cmd.Blit(cameraToUse, tempRT, settings.passthroughMaterial);

                // Blit: temp → camera (copy back to screen)
                cmd.Blit(tempRT, cameraTarget);

                // Release temp
                RenderTexture.ReleaseTemporary(tempRT);

                context.ExecuteCommandBuffer(cmd);
                CommandBufferPool.Release(cmd);
            }
            catch (System.Exception e)
            {
                Debug.LogError($"Camera passthrough render pass error: {e.Message}\n{e.StackTrace}");
            }
        }
    }
}