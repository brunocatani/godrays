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
      "stereoTargetWidth != perEyeWidth * 2u"
      "stereoTargetHeight != perEyeHeight"
      "translation[12] = -camera.origin[eye][0]"
      "translation[13] = -camera.origin[eye][1]"
      "translation[14] = -camera.origin[eye][2]"
      "multiplyMatrices(\n                translation,\n                camera.recordMatrix50[eye])"
      "multiplyMatrices(\n                absoluteView,\n                camera.recordMatrix90[eye])"
      "viewer.projection = camera.recordMatrix90[eye]"
      "viewer.viewProjection = absoluteViewProjection"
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
      "result.sourceIntensity = godraysData.intensity")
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
