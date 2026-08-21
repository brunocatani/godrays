function(godrays_verify_gfsdk_descriptors source_path header_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "GFSDK descriptor source is missing: ${source_path}")
  endif()
  if(NOT EXISTS "${header_path}")
    message(FATAL_ERROR "GFSDK descriptor header is missing: ${header_path}")
  endif()

  file(READ "${source_path}" descriptor_source)
  file(READ "${header_path}" descriptor_header)
  set(combined_source "${descriptor_header}\n${descriptor_source}")
  foreach(required_text IN ITEMS
      "offsetof(GfsdkViewerDesc, projection) == 0x00"
      "offsetof(GfsdkViewerDesc, viewProjection) == 0x40"
      "offsetof(GfsdkViewerDesc, eyePosition) == 0x80"
      "offsetof(GfsdkViewerDesc, viewportWidth) == 0x8C"
      "offsetof(GfsdkViewerDesc, viewportHeight) == 0x90"
      "sizeof(GfsdkViewerDesc) == 0x94"
      "offsetof(GfsdkMediumDesc, airScatter) == 0x00"
      "offsetof(GfsdkMediumDesc, forwardScatter) == 0x0C"
      "offsetof(GfsdkMediumDesc, backScatter) == 0x18"
      "offsetof(GfsdkMediumDesc, forwardPhase) == 0x24"
      "offsetof(GfsdkMediumDesc, backPhase) == 0x28"
      "offsetof(GfsdkMediumDesc, sigmaAbsorption) == 0x2C"
      "sizeof(GfsdkMediumDesc) == 0x38"
      "offsetof(GfsdkLightDesc, type) == 0x00"
      "offsetof(GfsdkLightDesc, lightToWorld) == 0x04"
      "offsetof(GfsdkLightDesc, lightColor) == 0x44"
      "offsetof(GfsdkLightDesc, lightDirection) == 0x50"
      "offsetof(GfsdkLightDesc, lightToEyeDepth) == 0x5C"
      "offsetof(GfsdkLightDesc, typeTail) == 0x60"
      "sizeof(GfsdkLightDesc) == 0x80"
      "offsetof(GfsdkShadowMapRecord, viewportX) == 0x00"
      "offsetof(GfsdkShadowMapRecord, viewportY) == 0x04"
      "offsetof(GfsdkShadowMapRecord, viewportWidth) == 0x08"
      "offsetof(GfsdkShadowMapRecord, viewportHeight) == 0x0C"
      "offsetof(GfsdkShadowMapRecord, lightProjection) == 0x10"
      "offsetof(GfsdkShadowMapRecord, arrayIndex) == 0x50"
      "sizeof(GfsdkShadowMapRecord) == 0x54"
      "offsetof(GfsdkShadowMapDesc, layout) == 0x00"
      "offsetof(GfsdkShadowMapDesc, textureWidth) == 0x04"
      "offsetof(GfsdkShadowMapDesc, textureHeight) == 0x08"
      "offsetof(GfsdkShadowMapDesc, records) == 0x0C"
      "sizeof(GfsdkShadowMapDesc) == 0x15C"
      "offsetof(GfsdkPostProcessDesc, fogLight) == 0x00"
      "offsetof(GfsdkPostProcessDesc, intensity) == 0x0C"
      "offsetof(GfsdkPostProcessDesc, doFog) == 0x10"
      "offsetof(GfsdkPostProcessDesc, ignoreSkyFog) == 0x11"
      "offsetof(GfsdkPostProcessDesc, reserved) == 0x12"
      "offsetof(GfsdkPostProcessDesc, multiScattering) == 0x14"
      "offsetof(GfsdkPostProcessDesc, historyFactor) == 0x18"
      "offsetof(GfsdkPostProcessDesc, filterThreshold) == 0x1C"
      "offsetof(GfsdkPostProcessDesc, historyTransform) == 0x20"
      "sizeof(GfsdkPostProcessDesc) == 0x60"
      "stereoTargetWidth != perEyeWidth * 2u"
      "stereoTargetHeight != perEyeHeight"
      "translation[12] = -camera.origin[eye][0]"
      "translation[13] = -camera.origin[eye][1]"
      "translation[14] = -camera.origin[eye][2]"
      "multiplyMatrices(\n                translation,\n                camera.recordMatrix50[eye])"
      "multiplyMatrices(\n                absoluteView,\n                camera.recordMatrix90[eye])"
      "multiplyMatrices(\n                translation,\n                camera.recordMatrixD0[eye])"
      "viewer.projection = camera.recordMatrix90[eye]"
      "viewer.viewProjection = cameraRelativeAbsoluteProduct"
      "viewer.viewportWidth = perEyeWidth"
      "viewer.viewportHeight = perEyeHeight"
      "mediumUnitScale = 0.0001f"
      "godraysData.medium[component] * mediumUnitScale"
      "godraysData.medium[3 + component] * mediumUnitScale"
      "godraysData.medium[6 + component] * mediumUnitScale"
      "result.descriptor.forwardPhase = godraysData.medium[9]"
      "result.descriptor.backPhase = godraysData.medium[10]"
      "result.descriptor.sigmaAbsorption.fill(0.0f)"
      "beginDistanceScale = 1.0f"
      "result.beginDistanceScale = beginDistanceScale"
      "result.sourceIntensity = godraysData.intensity"
      "directionalLightType = 0u"
      "directionalLightToEyeDepth = 5000.0f"
      "directionNormalizationTolerance = 1.0e-4f"
      "stereoDirectionTolerance = 1.0e-5f"
      "result.eyeDirectionDifference > stereoDirectionTolerance"
      "source.eyeDirection[0][component] +\n                    source.eyeDirection[1][component]"
      "result.descriptor.type = directionalLightType"
      "result.descriptor.lightToWorld.fill(0.0f)"
      "result.descriptor.lightColor = source.color"
      "result.descriptor.lightDirection[component] =\n                meanDirection[component] / meanNorm"
      "result.descriptor.lightToEyeDepth = directionalLightToEyeDepth"
      "result.descriptor.typeTail.fill(0.0f)"
      "directionalArrayLayoutBase = 4u"
      "textureBiasInverse{"
      "-1.0f, -1.0f, 0.0f, 1.0f"
      "source.firstArraySlice != 0"
      "source.viewArraySize != source.textureArraySize"
      "source.cascadeMask != contiguousMask"
      "source.availableCascadeCount < result.activeCascadeCount"
      "source.projectionPopulated[cascade]"
      "textureProjection,\n                textureBiasInverse"
      "clipProjection,\n                clipToTextureBias"
      "record.viewportWidth = source.textureWidth"
      "record.viewportHeight = source.textureHeight"
      "record.lightProjection = clipProjection"
      "record.arrayIndex = static_cast<std::uint32_t>(cascade)"
      "directionalBaseGridResolution = 64u"
      "minimumGridDivisor = 1u"
      "maximumGridDivisor = 8u"
      "volumeBlendFactor = 1.0f"
      "godrayShadowBias = 0.0015f"
      "postProcessMultiScattering = 0.01f"
      "postProcessHistoryFactor = 0.98f"
      "postProcessFilterThreshold = 0.01f"
      "applyBlendFactor = 1.0f"
      "DirectionalQualitySettings{ 32.0f, 2u }"
      "DirectionalQualitySettings{ 16.0f, 2u }"
      "DirectionalQualitySettings{ 8.0f, 1u }"
      "source.qualityIndex >= directionalQualitySettings.size()"
      "source.gridDivisor < minimumGridDivisor"
      "source.gridDivisor > maximumGridDivisor"
      "directionalBaseGridResolution / source.gridDivisor"
      "descriptor.historyTransform =\n                viewers.eyes[eye].viewProjection")
    string(FIND "${combined_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK descriptor contract regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "GFSDK_GodraysLib_BeginAccumulation"
      "GFSDK_GodraysLib_GetInternalDepth"
      "GFSDK_GodraysLib_RenderVolume"
      "GFSDK_GodraysLib_EndAccumulation"
      "GFSDK_GodraysLib_ApplyLighting")
    string(FIND "${combined_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "GFSDK descriptor assembler must remain non-rendering: '${forbidden_text}' appears")
    endif()
  endforeach()
endfunction()

if(DEFINED GFSDK_DESCRIPTORS_SOURCE AND
    DEFINED GFSDK_DESCRIPTORS_HEADER)
  godrays_verify_gfsdk_descriptors(
    "${GFSDK_DESCRIPTORS_SOURCE}"
    "${GFSDK_DESCRIPTORS_HEADER}")
endif()
