function(godrays_verify_sunbeams_stereo_fix fix_path header_path shader_path hook_path loader_path)
  foreach(required_path IN ITEMS
      "${fix_path}"
      "${header_path}"
      "${shader_path}"
      "${hook_path}"
      "${loader_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Retained Sunbeams stereo correction source is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${fix_path}" fix_source)
  file(READ "${header_path}" header_source)
  file(READ "${shader_path}" shader_source)
  file(READ "${hook_path}" hook_source)
  file(READ "${loader_path}" loader_source)

  foreach(required_fix_text IN ITEMS
      "stockSunbeamsPixelShaderSize = 984"
      "0x49DDA6DC"
      "0x06867B4F"
      "0xEC9E571F"
      "0xF250865B"
      "0x08F64FA7FA0F242A"
      "std::memcmp(bytes, \"DXBC\", 4)"
      "fnv1a(bytecode, bytecodeLength) =="
      "D3DCompile("
      "D3DCOMPILE_ENABLE_STRICTNESS"
      "D3DCOMPILE_WARNINGS_ARE_ERRORS"
      "D3DCOMPILE_OPTIMIZATION_LEVEL3"
      "sunbeams_stereo_shaders::receiverDiagnosticCompute"
      "sunbeams_stereo_shaders::nativeCompositePixel"
      "FO4VRGodraysNativeSunbeamsCompositePS"
      "FO4VRGodraysSunbeamsReceiverDiagnosticCS"
      "cs_5_0"
      "publishedDiagnosticBytecode.store("
      "publishedDiagnosticBytecodeLength.store("
      "acquireSunbeamsDiagnosticShaderBytecode()"
      "acquireSunbeamsNativeCompositeBytecode()"
      "recordSunbeamsNativeCompositeCreation("
      "selectSunbeamsNativeCompositePixelShader("
      "isSunbeamsNativeCompositePixelShader("
      "replacementReady.store(true, std::memory_order_release)"
      "replacementEnabled.store(accepted, std::memory_order_release)"
      "setSunbeamsStereoFixEnabled("
      "selectSunbeamsStereoPixelShader("
      "recordSunbeamsStereoPixelShaderCreation(")
    string(FIND "${fix_source}\n${header_source}"
      "${required_fix_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams exact-identity regression: '${required_fix_text}' is absent")
    endif()
  endforeach()

  foreach(required_selection_text IN ITEMS
      "!fix.replacementReady.load(std::memory_order_acquire)"
      "!fix.replacementEnabled.load(std::memory_order_acquire)")
    string(FIND "${fix_source}" "${required_selection_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams activation regression: '${required_selection_text}' is absent")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "cbuffer ImageSpaceConstants : register(b2)"
      "Texture2D Image : register(t0)"
      "Texture2D Normal : register(t1)"
      "SamplerState ImageSampler : register(s0)"
      "SamplerState NormalSampler : register(s1)"
      "packedUv.x >= 0.5f ? 1.0f : 0.0f"
      "eyeBase = eyeIndex * 0.5f"
      "eyeLocalX = saturate((packedUv.x - eyeBase) * 2.0f)"
      "directionalSampling = SunParams.x > 14.0f"
      "SunParams.x - 16.0f"
      "packedDirectionalVector = float2("
      "encodedDirection.x * 0.5f"
      "-encodedDirection.y"
      "directionalLengthSquared = max("
      "if (directionalSampling)"
      "sampleRay = packedDirectionalVector *"
      "rsqrt(directionalLengthSquared)"
      "maximumSampleExtent = 2.0f"
      "maximumSampleExtent = 1.0f"
      "eyeMinX = eyeBase + TexelSize.x * 0.5f"
      "eyeMaxX = eyeBase + 0.5f - TexelSize.x * 0.5f"
      "eyeMinY = TexelSize.y * 0.5f"
      "eyeMaxY = 1.0f - TexelSize.y * 0.5f"
      "sampleRay = float2("
      "(SunParams.x - eyeLocalX) * 0.5f"
      "(1.0f - SunParams.y) - packedUv.y"
      "if (sampleRay.x > 0.0f)"
      "if (sampleRay.y > 0.0f)"
      "sampleExtent = min("
      "clippedSampleExtent = clamp("
      "sampleRay * clippedSampleExtent / 128.0f"
      "sampleIndex < 128u"
      "clamp(sampleUv.x, eyeMinX, eyeMaxX)"
      "clamp(sampleUv.y, eyeMinY, eyeMaxY)"
      "Normal.SampleLevel("
      "maskUv,"
      "visibleSamples += mask == 1.0f ? 1.0f : 0.0f"
      "visibleSamples * GlareColor.x * SunParams.z"
      "0.0015625f"
      "float4(imageColor + glare.xxx, 1.0f)")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams eye-local shader regression: '${required_shader_text}' is absent from ${shader_path}")
    endif()
  endforeach()

  foreach(required_native_composite_shader_text IN ITEMS
      "inline constexpr char nativeCompositePixel[]"
      "Texture2D NativeEye0 : register(t2)"
      "Texture2D NativeEye1 : register(t3)"
      "Texture2D NativeInput0 : register(t4)"
      "Texture2D NativeInput1 : register(t5)"
      "Texture2D Image : register(t0)"
      "SamplerState ImageSampler : register(s0)"
      "input.uv.x >= 0.5f"
      "NativeEye1.Sample(ImageSampler, eyeUv).rgb"
      "NativeEye0.Sample(ImageSampler, eyeUv).rgb"
      "NativeInput1.Sample(ImageSampler, eyeUv).rgb"
      "NativeInput0.Sample(ImageSampler, eyeUv).rgb"
      "nativeValuesFinite ="
      "all(isfinite(nativeOutput))"
      "all(isfinite(nativeInput))"
      "all(isfinite(nativeDelta))"
      "volumetricScattering = nativeValuesFinite ?"
      "max(nativeDelta, 0.0f)"
      "sceneColor + volumetricScattering")
    string(FIND "${shader_source}"
      "${required_native_composite_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Native GFSDK Sunbeams final-composite regression: '${required_native_composite_shader_text}' is absent")
    endif()
  endforeach()

  foreach(required_diagnostic_shader_text IN ITEMS
      "inline constexpr char receiverDiagnosticCompute[]"
      "cbuffer WorldVolume : register(b0)"
      "Texture2D<float> SceneDepth : register(t0)"
      "Texture2DArray<float> DirectionalShadow : register(t1)"
      "SamplerComparisonState ShadowComparison : register(s0)"
      "RWStructuredBuffer<float4> Results : register(u0)"
      "[numthreads(8, 1, 1)]"
      "probe * 35u"
      "sampleIndex < 32u"
      "Results[outputBase + 1u + sampleIndex]")
    string(FIND "${shader_source}"
      "${required_diagnostic_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Sunbeams receiver diagnostic shader regression: '${required_diagnostic_shader_text}' is absent")
    endif()
  endforeach()

  foreach(required_hook_text IN ITEMS
      "const auto selection = selectSunbeamsStereoPixelShader("
      "selection.bytecode"
      "selection.bytecodeLength"
      "if (selection.replacementSelected && FAILED(result))"
      "*shader = nullptr"
      "bytecode,\n                    bytecodeLength"
      "recordSunbeamsStereoPixelShaderCreation("
      "acquireSunbeamsNativeCompositeBytecode()"
      "nativeCompositeShader.GetAddressOf()"
      "recordSunbeamsNativeCompositeCreation("
      "selectSunbeamsNativeCompositePixelShader(shader)")
    string(FIND "${hook_source}" "${required_hook_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams creation/fallback regression: '${required_hook_text}' is absent from ${hook_path}")
    endif()
  endforeach()

  string(FIND "${hook_source}"
    "boundShader = nullptr" null_handoff_at)
  if(NOT null_handoff_at EQUAL -1)
    message(FATAL_ERROR
      "Native GFSDK Sunbeams handoff must run the guarded final-composite shader instead of binding a null pixel shader")
  endif()

  string(FIND "${loader_source}"
    "prepareSunbeamsStereoFix()" prepare_at)
  string(FIND "${loader_source}"
    "installEarlyD3D11Bootstrap()" bootstrap_at)
  if(prepare_at EQUAL -1 OR bootstrap_at EQUAL -1 OR
      NOT prepare_at LESS bootstrap_at)
    message(FATAL_ERROR
      "Retained Sunbeams replacement must be prepared before the early D3D11 bootstrap is installed")
  endif()

  foreach(forbidden_shader_text IN ITEMS
      "for (uint sampleIndex = 0u; sampleIndex < 64u"
      "visibleSamples * 0.5f"
      "Image.SampleLevel("
      "saturate(SunParams.x)"
      "saturate(CameraParams"
      "CameraParams.zw : CameraParams.xy"
      "directionalSampling ?"
      "discard;")
    string(FIND "${shader_source}" "${forbidden_shader_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Retained Sunbeams fidelity regression: forbidden shader implementation '${forbidden_shader_text}' appears in ${shader_path}")
    endif()
  endforeach()
endfunction()

if(DEFINED SUNBEAMS_STEREO_FIX_SOURCE AND
    DEFINED SUNBEAMS_STEREO_FIX_HEADER AND
    DEFINED SUNBEAMS_STEREO_SHADER_SOURCE AND
    DEFINED SHADOW_RESOURCE_DIAGNOSTIC_SOURCE AND
    DEFINED LOADER_SOURCE)
  godrays_verify_sunbeams_stereo_fix(
    "${SUNBEAMS_STEREO_FIX_SOURCE}"
    "${SUNBEAMS_STEREO_FIX_HEADER}"
    "${SUNBEAMS_STEREO_SHADER_SOURCE}"
    "${SHADOW_RESOURCE_DIAGNOSTIC_SOURCE}"
    "${LOADER_SOURCE}")
endif()
