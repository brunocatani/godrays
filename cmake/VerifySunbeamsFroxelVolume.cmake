function(godrays_verify_sunbeams_froxel_volume
    volume_path
    volume_header_path
    shader_path
    renderer_path
    state_guard_path
    state_guard_header_path)
  foreach(required_path IN ITEMS
      "${volume_path}"
      "${volume_header_path}"
      "${shader_path}"
      "${renderer_path}"
      "${state_guard_path}"
      "${state_guard_header_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Owned froxel contract source is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${volume_path}" volume_source)
  file(READ "${volume_header_path}" volume_header)
  file(READ "${shader_path}" shader_source)
  file(READ "${renderer_path}" renderer_source)
  file(READ "${state_guard_path}" state_guard_source)
  file(READ "${state_guard_header_path}" state_guard_header)

  foreach(required_header_text IN ITEMS
      "class SunbeamsFroxelVolume final"
      "widthPerEye = 320"
      "width = widthPerEye * 2"
      "height = 192"
      "depth = 96"
      "initializeResources()"
      "integratedVolumeSource()"
      "SunbeamsFroxelVolumeSnapshot")
    string(FIND "${volume_header}" "${required_header_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned froxel public contract regression: '${required_header_text}' is absent")
    endif()
  endforeach()

  foreach(required_source_text IN ITEMS
      "FO4VRGodraysFroxelGenerateCS"
      "FO4VRGodraysFroxelIntegrateCS"
      "D3DCOMPILE_WARNINGS_ARE_ERRORS"
      "D3D11_FORMAT_SUPPORT_TEXTURE3D"
      "D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW"
      "D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD"
      "D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE"
      "DXGI_FORMAT_R16_FLOAT"
      "DXGI_FORMAT_R32_FLOAT"
      "D3D11_SRV_DIMENSION_TEXTURE3D"
      "D3D11_UAV_DIMENSION_TEXTURE3D"
      "CSSetShaderResources(0, 1, &directionalShadow)"
      "CSSetUnorderedAccessViews("
      "dispatchCount(depth, 4u)"
      "dispatchCount(width, 8u)"
      "context->CSSetShader(nullptr, nullptr, 0)")
    string(FIND "${volume_source}" "${required_source_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned froxel runtime regression: '${required_source_text}' is absent")
    endif()
  endforeach()

  foreach(required_shader_text IN ITEMS
      "RWTexture3D<float> DensityVolume"
      "[numthreads(8, 8, 4)]"
      "const uint eyeWidth = volumeWidth >> 1u"
      "const uint eye = dispatchId.x < eyeWidth ? 0u : 1u"
      "stepCoefficients[8]"
      "SamplingParameters.y & 7u"
      "float4 CurrentEyeOrigin[2]"
      "float4 DensityParameters"
      "densityHash("
      "densityNoise("
      "sampleDensity("
      "worldPosition * DensityParameters.x"
      "terminalTransmittance"
      "startTransmittance - endTransmittance"
      "visibility * density * opticalWeight"
      "sliceLighting"
      "SamplerComparisonState ShadowComparison"
      "DirectionalShadow.SampleCmpLevelZero("
      "sampleNativeWorldShadow("
      "[numthreads(8, 8, 1)]"
      "accumulatedDensity"
      "DensityVolume[coordinate] = accumulatedDensity")
    string(FIND "${shader_source}" "${required_shader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned froxel shader regression: '${required_shader_text}' is absent")
    endif()
  endforeach()

  foreach(required_renderer_text IN ITEMS
      "SunbeamsFroxelVolume froxelVolume"
      "state.froxelVolume.prepareShaders()"
      "state.froxelVolume.initializeDevice(device)"
      "state.froxelVolume.initializeResources()"
      "state.froxelVolume.dispatch("
      "state.hybridRaymarchShader.Get()"
      "state.froxelVolume.integratedVolumeSource()")
    string(FIND "${renderer_source}" "${required_renderer_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned froxel integration regression: '${required_renderer_text}' is absent")
    endif()
  endforeach()

  foreach(required_guard_text IN ITEMS
      "CSGetShader("
      "CSSetShader("
      "CSGetShaderResources("
      "CSSetShaderResources("
      "CSGetUnorderedAccessViews("
      "CSSetUnorderedAccessViews("
      "releaseClassInstances(computeClasses_")
    string(FIND "${state_guard_source}\n${state_guard_header}"
      "${required_guard_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned froxel state-restoration regression: '${required_guard_text}' is absent")
    endif()
  endforeach()

  string(FIND "${state_guard_source}\n${state_guard_header}"
    "computeConstantBufferSlots = 5" compute_constant_slots)
  if(compute_constant_slots EQUAL -1)
    message(FATAL_ERROR
      "Volumetric lighting no longer preserves all five compute constant buffers")
  endif()

  string(FIND "${state_guard_header}"
    "pixelResourceSlots = 5" pixel_resource_slots)
  if(pixel_resource_slots EQUAL -1)
    message(FATAL_ERROR
      "Volumetric lighting no longer preserves all five pixel resources")
  endif()

  foreach(forbidden_text IN ITEMS
      "state.raymarchShader"
      "sunbeams_owned_shaders::raymarch"
      "sunbeams_froxel_shaders::apply"
      "applyShader()"
      "RWTexture3D<float4> AtmosphereVolume"
      "DXGI_FORMAT_R16G16B16A16_FLOAT"
      "DXGI_FORMAT_R32G32B32A32_FLOAT"
      "ShaftScatteringGain"
      "sourceRadiance"
      "accumulatedOpticalDepth")
    string(FIND "${renderer_source}\n${shader_source}"
      "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Superseded 2D raymarch path remains: '${forbidden_text}'")
    endif()
  endforeach()

  foreach(forbidden_phase_text IN ITEMS
      "henyeyGreenstein("
      "InverseFourPi"
      "sourceAlignment")
    string(FIND "${shader_source}" "${forbidden_phase_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Owned froxel volume regained a gaze-dependent phase lobe: '${forbidden_phase_text}'")
    endif()
  endforeach()
endfunction()

if(DEFINED SUNBEAMS_FROXEL_VOLUME_SOURCE AND
    DEFINED SUNBEAMS_FROXEL_VOLUME_HEADER AND
    DEFINED SUNBEAMS_FROXEL_SHADER_SOURCE AND
    DEFINED SUNBEAMS_OWNED_RENDERER_SOURCE AND
    DEFINED D3D11_STATE_GUARD_SOURCE AND
    DEFINED D3D11_STATE_GUARD_HEADER)
  godrays_verify_sunbeams_froxel_volume(
    "${SUNBEAMS_FROXEL_VOLUME_SOURCE}"
    "${SUNBEAMS_FROXEL_VOLUME_HEADER}"
    "${SUNBEAMS_FROXEL_SHADER_SOURCE}"
    "${SUNBEAMS_OWNED_RENDERER_SOURCE}"
    "${D3D11_STATE_GUARD_SOURCE}"
    "${D3D11_STATE_GUARD_HEADER}")
endif()
