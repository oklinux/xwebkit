include(InspectorGResources.cmake)

set(WebKit_OUTPUT_NAME xwebkit-${WEBKITHBD_API_VERSION})
set(WebProcess_OUTPUT_NAME WebKitWebProcess)
set(NetworkProcess_OUTPUT_NAME WebKitNetworkProcess)
set(GPUProcess_OUTPUT_NAME WebKitGPUProcess)

file(MAKE_DIRECTORY ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2)
file(MAKE_DIRECTORY ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR})
file(MAKE_DIRECTORY ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION})
file(MAKE_DIRECTORY ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension)

configure_file(Shared/glib/BuildRevision.h.in ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/BuildRevision.h)
configure_file(UIProcess/API/hbd/WebKitVersion.h.in ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitVersion.h)
configure_file(hbd/xwebkit.pc.in ${WebKit2_PKGCONFIG_FILE} @ONLY)
configure_file(hbd/xwebkit-web-extension.pc.in ${WebKit2WebExtension_PKGCONFIG_FILE} @ONLY)

if (EXISTS "${TOOLS_DIR}/glib/apply-build-revision-to-files.py")
    add_custom_target(WebKit-build-revision
        ${PYTHON_EXECUTABLE} "${TOOLS_DIR}/glib/apply-build-revision-to-files.py" ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/BuildRevision.h ${WebKit2_PKGCONFIG_FILE} ${WebKit2WebExtension_PKGCONFIG_FILE}
        DEPENDS ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/BuildRevision.h ${WebKit2_PKGCONFIG_FILE} ${WebKit2WebExtension_PKGCONFIG_FILE}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR} VERBATIM)
    list(APPEND WebKit_DEPENDENCIES
        WebKit-build-revision
    )
endif ()

add_definitions(-DBUILDING_WEBKIT)
add_definitions(-DWEBKIT2_COMPILATION)
add_definitions(-DWEBKIT_DOM_USE_UNSTABLE_API)

add_definitions(-DPKGLIBEXECDIR="${LIBEXEC_INSTALL_DIR}")
add_definitions(-DLOCALEDIR="${CMAKE_INSTALL_FULL_LOCALEDIR}")
add_definitions(-DDATADIR="${CMAKE_INSTALL_FULL_DATADIR}")
add_definitions(-DLIBDIR="${LIB_INSTALL_DIR}")

if (NOT DEVELOPER_MODE AND NOT CMAKE_SYSTEM_NAME MATCHES "Darwin")
    WEBKIT_ADD_TARGET_PROPERTIES(WebKit LINK_FLAGS "-Wl,--version-script,${CMAKE_CURRENT_SOURCE_DIR}/webkitglib-symbols.map")
endif ()

set(WebKit_USE_PREFIX_HEADER ON)

list(APPEND WebKit_UNIFIED_SOURCE_LIST_FILES
    "SourcesHBD.txt"
)

list(APPEND WebKit_MESSAGES_IN_FILES
    UIProcess/ViewGestureController

#    WebProcess/hbd/HbdSettingsManagerProxy
    WebProcess/WebPage/ViewGestureGeometryCollector
)

list(APPEND WebKit_DERIVED_SOURCES
    # HBD: GObject/GLib API layer removed; do not compile GResource or GType registration sources.
    ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitDirectoryInputStreamData.cpp
)

if (ENABLE_WAYLAND_TARGET)
    list(APPEND WebKit_DERIVED_SOURCES
        ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitWaylandClientProtocol.c
        ${WebKit2Hbd_DERIVED_SOURCES_DIR}/pointer-constraints-unstable-v1-protocol.c
        ${WebKit2Hbd_DERIVED_SOURCES_DIR}/relative-pointer-unstable-v1-protocol.c
    )
endif ()

set(WebKit_DirectoryInputStream_DATA
    ${WEBKIT_DIR}/NetworkProcess/soup/Resources/directory.css
    ${WEBKIT_DIR}/NetworkProcess/soup/Resources/directory.js
)

add_custom_command(
    OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitDirectoryInputStreamData.cpp ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitDirectoryInputStreamData.h
    MAIN_DEPENDENCY ${WEBCORE_DIR}/css/make-css-file-arrays.pl
    DEPENDS ${WebKit_DirectoryInputStream_DATA}
    COMMAND ${PERL_EXECUTABLE} ${WEBCORE_DIR}/css/make-css-file-arrays.pl --defines "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}" --preprocessor "${CODE_GENERATOR_PREPROCESSOR}" ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitDirectoryInputStreamData.h ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitDirectoryInputStreamData.cpp ${WebKit_DirectoryInputStream_DATA}
    VERBATIM
)


set(WebKit2HBD_INSTALLED_HEADERS
    ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitEnumTypes.h
    ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitVersion.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitContextMenuItem.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitInputMethodContext.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebViewBase.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitApplicationInfo.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitAuthenticationRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitAutocleanups.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitAutomationSession.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitBackForwardList.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitBackForwardListItem.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitColorChooserRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitCredential.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitContextMenu.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitContextMenuActions.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitCookieManager.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitDefines.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitDeviceInfoPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitDownload.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitEditingCommands.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitEditorState.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitError.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitFaviconDatabase.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitFileChooserRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitFindController.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitFormSubmissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitForwardDeclarations.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitGeolocationManager.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitGeolocationPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitHitTestResult.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitInstallMissingMediaPluginsPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitJavascriptResult.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitMediaKeySystemPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitMemoryPressureSettings.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitMimeInfo.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitNavigationAction.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitNavigationPolicyDecision.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitNetworkProxySettings.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitNotificationPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitNotification.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitOptionMenu.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitOptionMenuItem.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitPlugin.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitPointerLockPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitPolicyDecision.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitPrintCustomWidget.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitPrintOperation.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitResponsePolicyDecision.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitScriptDialog.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitSecurityManager.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitSecurityOrigin.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitSettings.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURIRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURIResponse.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURISchemeRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURISchemeResponse.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURIUtilities.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitUserContent.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitUserContentFilterStore.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitUserContentManager.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitUserMediaPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitUserMessage.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebContext.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebInspector.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebResource.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebView.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebViewSessionState.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebsiteData.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebsiteDataAccessPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebsiteDataManager.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWindowProperties.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitWebsitePolicies.h
    ${WEBKIT_DIR}/UIProcess/API/hbd/webkit2.h
)

set(WebKitC_INSTALLED_HEADERS
    ${WEBKIT_DIR}/Shared/API/c/hbd/WKBaseHbd.h
    ${WEBKIT_DIR}/UIProcess/API/C/hbd/WKView.h

    ${WEBKIT_DIR}/Shared/API/c/WKArray.h
    ${WEBKIT_DIR}/Shared/API/c/WKBase.h
    ${WEBKIT_DIR}/Shared/API/c/WKCertificateInfo.h
    ${WEBKIT_DIR}/Shared/API/c/WKConnectionRef.h
    ${WEBKIT_DIR}/Shared/API/c/WKContextMenuItem.h
    ${WEBKIT_DIR}/Shared/API/c/WKContextMenuItemTypes.h
    ${WEBKIT_DIR}/Shared/API/c/WKData.h
    ${WEBKIT_DIR}/Shared/API/c/WKDeclarationSpecifiers.h
    ${WEBKIT_DIR}/Shared/API/c/WKDeprecated.h
    ${WEBKIT_DIR}/Shared/API/c/WKDiagnosticLoggingResultType.h
    ${WEBKIT_DIR}/Shared/API/c/WKDictionary.h
    ${WEBKIT_DIR}/Shared/API/c/WKErrorRef.h
    ${WEBKIT_DIR}/Shared/API/c/WKEvent.h
    ${WEBKIT_DIR}/Shared/API/c/WKFindOptions.h
    ${WEBKIT_DIR}/Shared/API/c/WKGeometry.h
    ${WEBKIT_DIR}/Shared/API/c/WKImage.h
    ${WEBKIT_DIR}/Shared/API/c/WKMutableArray.h
    ${WEBKIT_DIR}/Shared/API/c/WKMutableDictionary.h
    ${WEBKIT_DIR}/Shared/API/c/WKNumber.h
    ${WEBKIT_DIR}/Shared/API/c/WKPageLoadTypes.h
    ${WEBKIT_DIR}/Shared/API/c/WKPageLoadTypesPrivate.h
    ${WEBKIT_DIR}/Shared/API/c/WKPageVisibilityTypes.h
    ${WEBKIT_DIR}/Shared/API/c/WKPluginInformation.h
    ${WEBKIT_DIR}/Shared/API/c/WKSecurityOriginRef.h
    ${WEBKIT_DIR}/Shared/API/c/WKSerializedScriptValue.h
    ${WEBKIT_DIR}/Shared/API/c/WKString.h
    ${WEBKIT_DIR}/Shared/API/c/WKStringPrivate.h
    ${WEBKIT_DIR}/Shared/API/c/WKType.h
    ${WEBKIT_DIR}/Shared/API/c/WKURL.h
    ${WEBKIT_DIR}/Shared/API/c/WKURLRequest.h
    ${WEBKIT_DIR}/Shared/API/c/WKURLResponse.h
    ${WEBKIT_DIR}/Shared/API/c/WKUserContentInjectedFrames.h
    ${WEBKIT_DIR}/Shared/API/c/WKUserScriptInjectionTime.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKAuthenticationChallenge.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKAuthenticationDecisionListener.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKBackForwardListItemRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKBackForwardListRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContext.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContextConfigurationRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContextConnectionClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContextDownloadClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContextHistoryClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContextInjectedBundleClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKContextPrivate.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKCookieManager.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKCredential.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKCredentialTypes.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKDownload.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKFormSubmissionListener.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKFrame.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKFrameHandleRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKFrameInfoRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKFramePolicyListener.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKGeolocationManager.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKGeolocationPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKGeolocationPosition.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKHTTPCookieStoreRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKHitTestResult.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKIconDatabase.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKInspector.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKLayoutMode.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKMessageListener.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKMockDisplay.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKMockMediaDevice.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNativeEvent.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNavigationActionRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNavigationDataRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNavigationRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNavigationResponseRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNotification.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNotificationManager.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNotificationPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKNotificationProvider.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKOpenPanelParametersRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKOpenPanelResultListener.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPage.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageConfigurationRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageContextMenuClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageDiagnosticLoggingClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageFindClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageFindMatchesClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageFormClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageGroup.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageInjectedBundleClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageLoaderClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageNavigationClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPagePolicyClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPagePrivate.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageRenderingProgressEvents.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageStateClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPageUIClient.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPluginLoadPolicy.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPreferencesRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKPreferencesRefPrivate.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKProcessTerminationReason.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKProtectionSpace.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKProtectionSpaceTypes.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKResourceCacheManager.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKSessionStateRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKTestingSupport.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKTextChecker.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKUserContentControllerRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKUserContentExtensionStoreRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKUserMediaPermissionCheck.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKUserMediaPermissionRequest.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKUserScriptRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKViewportAttributes.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKWebsiteDataStoreConfigurationRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKWebsiteDataStoreRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKWebsitePolicies.h
    ${WEBKIT_DIR}/UIProcess/API/C/WKWindowFeaturesRef.h
    ${WEBKIT_DIR}/UIProcess/API/C/WebKit2_C.h

    ${WEBKIT_DIR}/UIProcess/API/cpp/WKRetainPtr.h
)

set(WebKit2WebExtension_INSTALLED_HEADERS
    ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitWebProcessEnumTypes.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitConsoleMessage.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitFrame.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitScriptWorld.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebEditor.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebExtension.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebExtensionAutocleanups.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebHitTestResult.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebPage.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/webkit-web-extension.h
)

set(WebKitDOM_INSTALLED_HEADERS
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/webkitdomautocleanups.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/webkitdomdefines.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/webkitdom.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMAttr.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMBlob.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCDATASection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCharacterData.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMClientRect.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMClientRectList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMComment.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSRule.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSRuleList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSStyleDeclaration.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSStyleSheet.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSValue.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCustom.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCustomUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDeprecated.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocumentFragment.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocumentFragmentUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocument.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocumentType.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocumentUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMImplementation.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMSelection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMTokenList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMWindow.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMWindowUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMElementUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMEventTarget.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMFile.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMFileList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLAnchorElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLAppletElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLAreaElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLBaseElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLBodyElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLBRElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLButtonElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLCanvasElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLCollection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDirectoryElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDivElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDListElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDocument.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLElementUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLEmbedElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFieldSetElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFontElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFormElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFrameElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFrameSetElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHeadElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHeadingElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHRElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHtmlElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLIFrameElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLImageElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLInputElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLabelElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLegendElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLIElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLinkElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMapElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMarqueeElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMenuElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMetaElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLModElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLObjectElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOListElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOptGroupElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOptionElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOptionsCollection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLParagraphElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLParamElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLPreElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLQuoteElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLScriptElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLSelectElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLStyleElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableCaptionElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableCellElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableColElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableRowElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableSectionElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTextAreaElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTitleElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLUListElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMKeyboardEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMMediaList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMMouseEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNamedNodeMap.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNodeFilter.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNode.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNodeIterator.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNodeList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMObject.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMProcessingInstruction.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMRange.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMRangeUnstable.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMStyleSheet.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMStyleSheetList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMText.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMTreeWalker.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMUIEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMWheelEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMXPathExpression.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMXPathNSResolver.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMXPathResult.h
)

set(WebKitDOM_HBDDOC_HEADERS
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMAttr.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMBlob.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCDATASection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCharacterData.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMClientRect.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMClientRectList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMComment.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSRule.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSRuleList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSStyleDeclaration.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSStyleSheet.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCSSValue.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMCustom.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDeprecated.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocumentFragment.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocument.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDocumentType.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMImplementation.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMSelection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMTokenList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMDOMWindow.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMEventTarget.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMFile.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMFileList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLAnchorElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLAppletElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLAreaElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLBaseElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLBodyElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLBRElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLButtonElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLCanvasElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLCollection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDirectoryElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDivElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDListElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLDocument.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLEmbedElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFieldSetElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFontElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFormElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFrameElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLFrameSetElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHeadElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHeadingElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHRElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLHtmlElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLIFrameElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLImageElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLInputElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLabelElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLegendElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLIElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLLinkElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMapElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMarqueeElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMenuElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLMetaElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLModElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLObjectElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOListElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOptGroupElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOptionElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLOptionsCollection.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLParagraphElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLParamElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLPreElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLQuoteElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLScriptElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLSelectElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLStyleElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableCaptionElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableCellElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableColElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableRowElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTableSectionElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTextAreaElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLTitleElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMHTMLUListElement.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMKeyboardEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMMediaList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMMouseEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNamedNodeMap.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNodeFilter.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNode.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNodeIterator.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMNodeList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMObject.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMProcessingInstruction.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMRange.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMStyleSheet.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMStyleSheetList.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMText.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMTreeWalker.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMUIEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMWheelEvent.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMXPathExpression.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMXPathNSResolver.h
    ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/WebKitDOMXPathResult.h
)

# This is necessary because of a conflict between the HBD API WebKitVersion.h and one generated by WebCore.
list(INSERT WebKit_INCLUDE_DIRECTORIES 0
    "${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}"
    "${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}"
    "${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension"
    "${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2"
    "${WebKit2Hbd_DERIVED_SOURCES_DIR}"
)

list(APPEND WebKit_INCLUDE_DIRECTORIES
    "${WEBKIT_DIR}/NetworkProcess/glib"
    "${WEBKIT_DIR}/NetworkProcess/hbd"
    "${WEBKIT_DIR}/NetworkProcess/soup"
    "${WEBKIT_DIR}/NetworkProcess/unix"
    "${WEBKIT_DIR}/Platform/IPC/glib"
    "${WEBKIT_DIR}/Platform/IPC/unix"
    "${WEBKIT_DIR}/Platform/classifier"
    "${WEBKIT_DIR}/Platform/generic"
    "${WEBKIT_DIR}/Shared/API/c/hbd"
    "${WEBKIT_DIR}/Shared/API/glib"
    "${WEBKIT_DIR}/Shared/CoordinatedGraphics"
    "${WEBKIT_DIR}/Shared/CoordinatedGraphics/threadedcompositor"
    "${WEBKIT_DIR}/Shared/glib"
    "${WEBKIT_DIR}/Shared/hbd"
    "${WEBKIT_DIR}/Shared/linux"
    "${WEBKIT_DIR}/Shared/soup"
    "${WEBKIT_DIR}/UIProcess/API/C/cairo"
    "${WEBKIT_DIR}/UIProcess/API/C/hbd"
    "${WEBKIT_DIR}/UIProcess/API/glib"
#    "${WEBKIT_DIR}/UIProcess/API/gtk${GTK_API_VERSION}"
    "${WEBKIT_DIR}/UIProcess/API/hbd"
    "${WEBKIT_DIR}/UIProcess/CoordinatedGraphics"
    "${WEBKIT_DIR}/UIProcess/Inspector/glib"
    "${WEBKIT_DIR}/UIProcess/Inspector/hbd"
    "${WEBKIT_DIR}/UIProcess/geoclue"
    "${WEBKIT_DIR}/UIProcess/glib"
    "${WEBKIT_DIR}/UIProcess/gstreamer"
    "${WEBKIT_DIR}/UIProcess/hbd"
    "${WEBKIT_DIR}/UIProcess/linux"
    "${WEBKIT_DIR}/UIProcess/soup"
    "${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib"
    "${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib/DOM"
    "${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd"
    "${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM"
    "${WEBKIT_DIR}/WebProcess/Inspector/hbd"
    "${WEBKIT_DIR}/WebProcess/glib"
    "${WEBKIT_DIR}/WebProcess/hbd"
    "${WEBKIT_DIR}/WebProcess/soup"
    "${WEBKIT_DIR}/WebProcess/WebCoreSupport/hbd"
    "${WEBKIT_DIR}/WebProcess/WebCoreSupport/soup"
    "${WEBKIT_DIR}/WebProcess/WebPage/CoordinatedGraphics"
    "${WEBKIT_DIR}/WebProcess/WebPage/hbd"
    "${CMAKE_SOURCE_DIR}/Source/hbd-x11/include"
)

list(GET CMAKE_LIBRARY_PATH 0 _hbd_libdir)
get_filename_component(HBD_MULTIARCH_INCLUDE_DIR "${_hbd_libdir}/../../include/${CMAKE_LIBRARY_ARCHITECTURE}" ABSOLUTE)
if (EXISTS "${HBD_MULTIARCH_INCLUDE_DIR}")
    list(APPEND WebKit_SYSTEM_INCLUDE_DIRECTORIES ${HBD_MULTIARCH_INCLUDE_DIR})
endif ()

list(APPEND WebKit_SYSTEM_INCLUDE_DIRECTORIES
    ${ENCHANT_INCLUDE_DIRS}
    ${GIO_UNIX_INCLUDE_DIRS}
    ${GLIB_INCLUDE_DIRS}
    ${HBD_INCLUDE_DIRS}
    ${LIBSOUP_INCLUDE_DIRS}
)

if (USE_WPE_RENDERER)
    list(APPEND WebKit_INCLUDE_DIRECTORIES
        "${WEBKIT_DIR}/WebProcess/WebPage/libwpe"
    )
    list(APPEND WebKit_SYSTEM_INCLUDE_DIRECTORIES
        ${WPEBACKEND_FDO_INCLUDE_DIRS}
    )
endif ()

if (USE_LIBNOTIFY)
list(APPEND WebKit_SYSTEM_INCLUDE_DIRECTORIES
    ${LIBNOTIFY_INCLUDE_DIRS}
)
endif ()

set(WebKitCommonIncludeDirectories ${WebKit_INCLUDE_DIRECTORIES})
set(WebKitCommonSystemIncludeDirectories ${WebKit_SYSTEM_INCLUDE_DIRECTORIES})

list(APPEND WebProcess_SOURCES
    WebProcess/EntryPoint/unix/WebProcessMain.cpp
)

list(APPEND NetworkProcess_SOURCES
    NetworkProcess/EntryPoint/unix/NetworkProcessMain.cpp
)

list(APPEND GPUProcess_SOURCES
    GPUProcess/EntryPoint/unix/GPUProcessMain.cpp
)

if (USE_WPE_RENDERER)
    list(APPEND WebKit_LIBRARIES
      WPE::libwpe
      ${WPEBACKEND_FDO_LIBRARIES}
    )
endif ()


if (LIBNOTIFY_FOUND)
    list(APPEND WebKit_PRIVATE_LIBRARIES
        ${LIBNOTIFY_LIBRARIES}
    )
endif ()

if (USE_LIBWEBRTC)
    list(APPEND WebKit_SYSTEM_INCLUDE_DIRECTORIES
        "${THIRDPARTY_DIR}/libwebrtc/Source/"
        "${THIRDPARTY_DIR}/libwebrtc/Source/webrtc"
    )
endif ()

if (ENABLE_MEDIA_STREAM)
    list(APPEND WebKit_SOURCES
        UIProcess/glib/UserMediaPermissionRequestManagerProxyGLib.cpp

        WebProcess/glib/UserMediaCaptureManager.cpp
    )
    list(APPEND WebKit_MESSAGES_IN_FILES
        WebProcess/glib/UserMediaCaptureManager
    )
endif ()

# To generate WebKitEnumTypes.h we want to use all installed headers, except WebKitEnumTypes.h itself.
set(WebKit2HBD_ENUM_GENERATION_HEADERS ${WebKit2HBD_INSTALLED_HEADERS})
list(REMOVE_ITEM WebKit2HBD_ENUM_GENERATION_HEADERS ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitEnumTypes.h)
add_custom_command(
    OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitEnumTypes.h
           ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitEnumTypes.cpp
    DEPENDS ${WebKit2HBD_ENUM_GENERATION_HEADERS}

    COMMAND glib-mkenums --template ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitEnumTypes.h.template ${WebKit2HBD_ENUM_GENERATION_HEADERS} | sed s/web_kit/webkit/ | sed s/WEBKIT_TYPE_KIT/WEBKIT_TYPE/ > ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitEnumTypes.h

    COMMAND glib-mkenums --template ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitEnumTypes.cpp.template ${WebKit2HBD_ENUM_GENERATION_HEADERS} | sed s/web_kit/webkit/ > ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitEnumTypes.cpp
    VERBATIM
)

set(WebKit2HBD_WEB_PROCESS_ENUM_GENERATION_HEADERS ${WebKit2WebExtension_INSTALLED_HEADERS})
list(REMOVE_ITEM WebKit2HBD_WEB_PROCESS_ENUM_GENERATION_HEADERS ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitWebProcessEnumTypes.h)
add_custom_command(
    OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitWebProcessEnumTypes.h
           ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitWebProcessEnumTypes.cpp
    DEPENDS ${WebKit2HBD_WEB_PROCESS_ENUM_GENERATION_HEADERS}

    COMMAND glib-mkenums --template ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebProcessEnumTypes.h.template ${WebKit2HBD_WEB_PROCESS_ENUM_GENERATION_HEADERS} | sed s/web_kit/webkit/ | sed s/WEBKIT_TYPE_KIT/WEBKIT_TYPE/ > ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitWebProcessEnumTypes.h

    COMMAND glib-mkenums --template ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/WebKitWebProcessEnumTypes.cpp.template ${WebKit2HBD_WEB_PROCESS_ENUM_GENERATION_HEADERS} | sed s/web_kit/webkit/ > ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2/WebKitWebProcessEnumTypes.cpp
    VERBATIM
)

WEBKIT_BUILD_INSPECTOR_GRESOURCES(${WebKit2Hbd_DERIVED_SOURCES_DIR})

set(WebKitResources "")
#list(APPEND WebKitResources "<file alias=\"css/gtk-theme.css\">gtk-theme.css</file>\n")
list(APPEND WebKitResources "<file alias=\"images/missingImage\">missingImage.png</file>\n")
list(APPEND WebKitResources "<file alias=\"images/missingImage@2x\">missingImage@2x.png</file>\n")
list(APPEND WebKitResources "<file alias=\"images/missingImage@3x\">missingImage@3x.png</file>\n")
list(APPEND WebKitResources "<file alias=\"images/panIcon\">panIcon.png</file>\n")
list(APPEND WebKitResources "<file alias=\"images/textAreaResizeCorner\">textAreaResizeCorner.png</file>\n")
list(APPEND WebKitResources "<file alias=\"images/textAreaResizeCorner@2x\">textAreaResizeCorner@2x.png</file>\n")

if (ENABLE_WEB_AUDIO)
    list(APPEND WebKitResources
        "        <file alias=\"audio/Composite\">Composite.wav</file>\n"
    )
endif ()

file(WRITE ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitResourcesGResourceBundle.xml
    "<?xml version=1.0 encoding=UTF-8?>\n"
    "<gresources>\n"
    "    <gresource prefix=\"/org/xwebkit/resources\">\n"
    ${WebKitResources}
    "    </gresource>\n"
    "</gresources>\n"
)

add_custom_command(
    OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitResourcesGResourceBundle.c
    DEPENDS ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitResourcesGResourceBundle.xml
    COMMAND glib-compile-resources --generate --sourcedir=${CMAKE_SOURCE_DIR}/Source/WebCore/Resources --sourcedir=${CMAKE_SOURCE_DIR}/Source/WebCore/platform/audio/resources --sourcedir=${CMAKE_SOURCE_DIR}/Source/WebKit/Resources/hbd --target=${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitResourcesGResourceBundle.c ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitResourcesGResourceBundle.xml
    VERBATIM
)

if (ENABLE_WAYLAND_TARGET)
    # Wayland protocol extension.
    add_custom_command(
        OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitWaylandClientProtocol.c
        DEPENDS ${WEBKIT_DIR}/Shared/hbd/WebKitWaylandProtocol.xml
        COMMAND ${WAYLAND_SCANNER} server-header ${WEBKIT_DIR}/Shared/hbd/WebKitWaylandProtocol.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitWaylandServerProtocol.h
        COMMAND ${WAYLAND_SCANNER} client-header ${WEBKIT_DIR}/Shared/hbd/WebKitWaylandProtocol.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitWaylandClientProtocol.h
        COMMAND ${WAYLAND_SCANNER} private-code ${WEBKIT_DIR}/Shared/hbd/WebKitWaylandProtocol.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/WebKitWaylandClientProtocol.c
        VERBATIM
    )

    add_custom_command(
        OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/pointer-constraints-unstable-v1-protocol.c
        DEPENDS ${WAYLAND_PROTOCOLS_DATADIR}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml
        COMMAND ${WAYLAND_SCANNER} private-code ${WAYLAND_PROTOCOLS_DATADIR}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/pointer-constraints-unstable-v1-protocol.c
        COMMAND ${WAYLAND_SCANNER} client-header ${WAYLAND_PROTOCOLS_DATADIR}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/pointer-constraints-unstable-v1-client-protocol.h
        VERBATIM
    )

    add_custom_command(
        OUTPUT ${WebKit2Hbd_DERIVED_SOURCES_DIR}/relative-pointer-unstable-v1-protocol.c
        DEPENDS ${WAYLAND_PROTOCOLS_DATADIR}/unstable/relative-pointer/relative-pointer-unstable-v1.xml
        COMMAND ${WAYLAND_SCANNER} private-code ${WAYLAND_PROTOCOLS_DATADIR}/unstable/relative-pointer/relative-pointer-unstable-v1.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/relative-pointer-unstable-v1-protocol.c
        COMMAND ${WAYLAND_SCANNER} client-header ${WAYLAND_PROTOCOLS_DATADIR}/unstable/relative-pointer/relative-pointer-unstable-v1.xml ${WebKit2Hbd_DERIVED_SOURCES_DIR}/relative-pointer-unstable-v1-client-protocol.h
        VERBATIM
    )
endif ()

# Commands for building the built-in injected bundle.
add_library(xwebkitinjectedbundle MODULE "${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib/WebKitInjectedBundleMain.cpp")
ADD_WEBKIT_PREFIX_HEADER(xwebkitinjectedbundle)
target_link_libraries(xwebkitinjectedbundle WebKit)

target_include_directories(xwebkitinjectedbundle PRIVATE
    $<TARGET_PROPERTY:WebKit,INCLUDE_DIRECTORIES>
    "${DERIVED_SOURCES_DIR}/InjectedBundle"
    "${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}"
    "${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}"
    "${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2"
)

target_include_directories(xwebkitinjectedbundle SYSTEM PRIVATE
    ${WebKit_SYSTEM_INCLUDE_DIRECTORIES}
)

if (COMPILER_IS_GCC_OR_CLANG)
    WEBKIT_ADD_TARGET_CXX_FLAGS(xwebkitinjectedbundle -Wno-unused-parameter)
endif ()

# Add ${CMAKE_LIBRARY_OUTPUT_DIRECTORY} to LD_LIBRARY_PATH or DYLD_LIBRARY_PATH
if (APPLE)
    set(LOADER_LIBRARY_PATH_VAR "DYLD_LIBRARY_PATH")
    set(PREV_LOADER_LIBRARY_PATH "$ENV{DYLD_LIBRARY_PATH}")
else ()
    set(LOADER_LIBRARY_PATH_VAR "LD_LIBRARY_PATH")
    set(PREV_LOADER_LIBRARY_PATH "$ENV{LD_LIBRARY_PATH}")
endif ()

if (ENABLE_INTROSPECTION)
    string(COMPARE EQUAL "${PREV_LOADER_LIBRARY_PATH}" "" ld_library_path_does_not_exist)
    if (ld_library_path_does_not_exist)
        set(INTROSPECTION_ADDITIONAL_LIBRARY_PATH
            "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}"
        )
    else ()
        set(INTROSPECTION_ADDITIONAL_LIBRARY_PATH
            "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}:${PREV_LOADER_LIBRARY_PATH}"
        )
    endif ()

    # Add required -L flags from ${CMAKE_SHARED_LINKER_FLAGS} for g-ir-scanner
    string(REGEX MATCHALL "-L[^ ]*"
        INTROSPECTION_ADDITIONAL_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS}")

    if (${INTROSPECTION_HAVE_SOURCES_TOP_DIRS})
        set(GIR_SOURCES_TOP_DIRS "--sources-top-dirs=${CMAKE_BINARY_DIR}")
    endif ()

    add_custom_command(
        OUTPUT ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.gir
        DEPENDS WebKit
        DEPENDS ${CMAKE_BINARY_DIR}/JavaScriptCore-${WEBKITHBD_API_VERSION}.gir
        COMMAND CC=${CMAKE_C_COMPILER} CFLAGS=-Wno-deprecated-declarations LDFLAGS=
            ${LOADER_LIBRARY_PATH_VAR}="${INTROSPECTION_ADDITIONAL_LIBRARY_PATH}"
            ${INTROSPECTION_SCANNER}
            --quiet
            --warn-all
            --warn-error
            --symbol-prefix=webkit
            --identifier-prefix=WebKit
            --namespace=WebKit2
            --nsversion=${WEBKITHBD_API_VERSION}
            --include=GObject-2.0
            --include=Soup-${SOUP_API_VERSION}
            --include-uninstalled=${CMAKE_BINARY_DIR}/JavaScriptCore-${WEBKITHBD_API_VERSION}.gir
            --library=xwebkit-${WEBKITHBD_API_VERSION}
            --library=xwebkitjsc-${WEBKITHBD_API_VERSION}
            -L${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
            ${INTROSPECTION_ADDITIONAL_LINKER_FLAGS}
            --no-libtool
            --pkg=gobject-2.0
            --pkg=libsoup-${SOUP_API_VERSION}
            --pkg-export=xwebkit-${WEBKITHBD_API_VERSION}
            --output=${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.gir
            ${GIR_SOURCES_TOP_DIRS}
            --c-include="webkit2/webkit2.h"
            -DBUILDING_WEBKIT
            -DWEBKIT2_COMPILATION
            -I${CMAKE_SOURCE_DIR}/Source
            -I${WEBKIT_DIR}
            -I${WebKit2Hbd_DERIVED_SOURCES_DIR}
            -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}
            -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}
            -I${JavaScriptCore_FRAMEWORK_HEADERS_DIR}
            -I${JavaScriptCoreGLib_FRAMEWORK_HEADERS_DIR}
            -I${JavaScriptCoreGLib_DERIVED_SOURCES_DIR}
            ${WEBKIT_DIR}/Shared/API/glib/*.cpp
            ${WEBKIT_DIR}/UIProcess/API/glib/*.cpp
            ${WEBKIT_DIR}/UIProcess/API/hbd/*.cpp
    )

    add_custom_command(
        OUTPUT ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.gir
        DEPENDS ${CMAKE_BINARY_DIR}/JavaScriptCore-${WEBKITHBD_API_VERSION}.gir
        DEPENDS ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.gir
        COMMAND CC=${CMAKE_C_COMPILER} CFLAGS=-Wno-deprecated-declarations
            LDFLAGS="${INTROSPECTION_ADDITIONAL_LDFLAGS}"
            ${LOADER_LIBRARY_PATH_VAR}="${INTROSPECTION_ADDITIONAL_LIBRARY_PATH}"
            ${INTROSPECTION_SCANNER}
            --quiet
            --warn-all
            --warn-error
            --symbol-prefix=webkit
            --identifier-prefix=WebKit
            --namespace=WebKit2WebExtension
            --nsversion=${WEBKITHBD_API_VERSION}
            --include=GObject-2.0
            --include=Soup-${SOUP_API_VERSION}
            --include-uninstalled=${CMAKE_BINARY_DIR}/JavaScriptCore-${WEBKITHBD_API_VERSION}.gir
            --library=xwebkit-${WEBKITHBD_API_VERSION}
            --library=xwebkitjsc-${WEBKITHBD_API_VERSION}
            ${INTROSPECTION_ADDITIONAL_LIBRARIES}
            -L${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
            ${INTROSPECTION_ADDITIONAL_LINKER_FLAGS}
            --no-libtool
            --pkg=gobject-2.0
            --pkg=libsoup-${SOUP_API_VERSION}
            --pkg-export=xwebkit-web-extension-${WEBKITHBD_API_VERSION}
            --output=${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.gir
            ${GIR_SOURCES_TOP_DIRS}
            --c-include="webkit2/webkit-web-extension.h"
            -DBUILDING_WEBKIT
            -DWEBKIT2_COMPILATION
            -I${CMAKE_SOURCE_DIR}/Source
            -I${WEBKIT_DIR}
            -I${WebKit2Hbd_DERIVED_SOURCES_DIR}
            -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}
            -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}
            -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension
            -I${JavaScriptCore_FRAMEWORK_HEADERS_DIR}
            -I${JavaScriptCoreGLib_FRAMEWORK_HEADERS_DIR}
            -I${JavaScriptCoreGLib_DERIVED_SOURCES_DIR}
            -I${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd
            ${WebKitDOM_INSTALLED_HEADERS}
            ${WebKit2WebExtension_INSTALLED_HEADERS}
            ${WEBKIT_DIR}/Shared/API/glib/WebKitContextMenu.cpp
            ${WEBKIT_DIR}/Shared/API/glib/WebKitContextMenuItem.cpp
            ${WEBKIT_DIR}/Shared/API/glib/WebKitHitTestResult.cpp
            ${WEBKIT_DIR}/Shared/API/glib/WebKitUserMessage.cpp
            ${WEBKIT_DIR}/Shared/API/glib/WebKitURIRequest.cpp
            ${WEBKIT_DIR}/Shared/API/glib/WebKitURIResponse.cpp
            ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitContextMenuActions.h
            ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitHitTestResult.h
            ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURIRequest.h
            ${WEBKIT_DIR}/UIProcess/API/hbd/WebKitURIResponse.h
            ${WEBKIT_DIR}/UIProcess/API/gtk/WebKitURIResponse.h
            ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib/*.cpp
            ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib/DOM/*.cpp
    )

    add_custom_command(
        OUTPUT ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.typelib
        DEPENDS ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.gir
        COMMAND ${INTROSPECTION_COMPILER} --includedir=${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.gir -o ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.typelib
    )

    add_custom_command(
        OUTPUT ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.typelib
        DEPENDS ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.gir
        COMMAND ${INTROSPECTION_COMPILER} --includedir=${CMAKE_BINARY_DIR} ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.gir -o ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.typelib
    )

    ADD_TYPELIB(${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.typelib)
    ADD_TYPELIB(${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.typelib)
endif ()

install(TARGETS xwebkitinjectedbundle
        DESTINATION "${LIB_INSTALL_DIR}/xwebkit-${WEBKITHBD_API_VERSION}/injected-bundle"
)
install(FILES "${CMAKE_BINARY_DIR}/Source/WebKit/xwebkit-${WEBKITHBD_API_VERSION}.pc"
              "${CMAKE_BINARY_DIR}/Source/WebKit/xwebkit-web-extension-${WEBKITHBD_API_VERSION}.pc"
        DESTINATION "${LIB_INSTALL_DIR}/pkgconfig"
)
install(FILES ${WebKit2HBD_INSTALLED_HEADERS}
              ${WebKit2WebExtension_INSTALLED_HEADERS}
        DESTINATION "${WEBKITHBD_HEADER_INSTALL_DIR}/webkit2"
)
install(FILES ${WebKitDOM_INSTALLED_HEADERS}
        DESTINATION "${WEBKITHBD_HEADER_INSTALL_DIR}/webkitdom"
)

if (ENABLE_INTROSPECTION)
    install(FILES ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.gir
                  ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.gir
            DESTINATION ${INTROSPECTION_INSTALL_GIRDIR}
    )
    install(FILES ${CMAKE_BINARY_DIR}/WebKit2-${WEBKITHBD_API_VERSION}.typelib
                  ${CMAKE_BINARY_DIR}/WebKit2WebExtension-${WEBKITHBD_API_VERSION}.typelib
            DESTINATION ${INTROSPECTION_INSTALL_TYPELIBDIR}
    )
endif ()

file(WRITE ${CMAKE_BINARY_DIR}/hbddoc-xwebkit.cfg
    "[xwebkit-${WEBKITHBD_API_VERSION}]\n"
    "pkgconfig_file=${WebKit2_PKGCONFIG_FILE}\n"
    "decorator=WEBKIT_API|WEBKIT_DEPRECATED|WEBKIT_DEPRECATED_FOR\\(.+\\)\n"
    "deprecation_guard=WEBKIT_DISABLE_DEPRECATED\n"
    "namespace=webkit\n"
    "cflags=-I${CMAKE_SOURCE_DIR}/Source\n"
    "       -I${WEBKIT_DIR}/Shared/API/glib\n"
    "       -I${WEBKIT_DIR}/UIProcess/API/glib\n"
    "       -I${WEBKIT_DIR}/UIProcess/API/hbd\n"
    "       -I${WebKit2Hbd_DERIVED_SOURCES_DIR}\n"
    "       -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}\n"
    "       -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}\n"
    "doc_dir=${WEBKIT_DIR}/UIProcess/API/hbd/docs\n"
    "source_dirs=${WEBKIT_DIR}/Shared/API/glib\n"
    "            ${WEBKIT_DIR}/UIProcess/API/glib\n"
#    "            ${WEBKIT_DIR}/UIProcess/API/gtk${GTK_API_VERSION}\n"
    "            ${WEBKIT_DIR}/UIProcess/API/hbd\n"
    "            ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib\n"
    "            ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd\n"
    "            ${WebKit2Hbd_DERIVED_SOURCES_DIR}/webkit2\n"
    "headers=${WebKit2HBD_ENUM_GENERATION_HEADERS} ${WebKit2WebExtension_INSTALLED_HEADERS}\n"
    "main_sgml_file=xwebkit-docs.sgml\n"
)

file(WRITE ${CMAKE_BINARY_DIR}/hbddoc-webkitdom.cfg
    "[webkitdomhbd-${WEBKITHBD_API_VERSION}]\n"
    "pkgconfig_file=${WebKit2_PKGCONFIG_FILE}\n"
    "decorator=WEBKIT_API|WEBKIT_DEPRECATED|WEBKIT_DEPRECATED_FOR\\(.+\\)\n"
    "deprecation_guard=WEBKIT_DISABLE_DEPRECATED\n"
    "namespace=webkit_dom\n"
    "cflags=-I${CMAKE_SOURCE_DIR}/Source\n"
    "       -I${WEBKIT_DIR}/WebProcess/InjectedBundle/API/gtk/DOM\n"
    "       -I${WebKit2Hbd_DERIVED_SOURCES_DIR}\n"
    "       -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}\n"
    "       -I${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}\n"
    "doc_dir=${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM/docs\n"
    "source_dirs=${WEBKIT_DIR}/WebProcess/InjectedBundle/API/glib/DOM\n"
    "            ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM\n"
    "headers=${WebKitDOM_HBDDOC_HEADERS}\n"
    "main_sgml_file=webkitdomhbd-docs.sgml\n"
)

add_custom_target(WebKit-forwarding-headers
    COMMAND ${PERL_EXECUTABLE} ${WEBKIT_DIR}/Scripts/generate-forwarding-headers.pl --include-path ${WEBKIT_DIR} --output ${FORWARDING_HEADERS_DIR} --platform hbd --platform soup
)

# These symbolic link allows includes like #include <webkit2/WebkitWebView.h> which simulates installed headers.
add_custom_command(
    OUTPUT ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/webkit2
    DEPENDS ${WEBKIT_DIR}/UIProcess/API/hbd
    COMMAND ln -n -s -f ${WEBKIT_DIR}/UIProcess/API/hbd ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/webkit2
)
add_custom_command(
    OUTPUT ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}/webkit2
    DEPENDS ${WEBKIT_DIR}/UIProcess/API/hbd${HBD_API_VERSION}
    COMMAND ln -n -s -f ${WEBKIT_DIR}/UIProcess/API/hbd${HBD_API_VERSION} ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}/webkit2
)
add_custom_command(
    OUTPUT ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension/webkit2
    DEPENDS ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd
    COMMAND ln -n -s -f ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension/webkit2
)
add_custom_command(
    OUTPUT ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension/webkitdom
    DEPENDS ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM
    COMMAND ln -n -s -f ${WEBKIT_DIR}/WebProcess/InjectedBundle/API/hbd/DOM ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension/webkitdom
)
add_custom_target(WebKit-fake-api-headers
    DEPENDS ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/webkit2
            ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-${WEBKITHBD_API_VERSION}/webkit2
            ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension/webkit2
            ${WebKit2Hbd_FRAMEWORK_HEADERS_DIR}/xwebkit-webextension/webkitdom
)

list(APPEND WebKit_DEPENDENCIES
     WebKit-fake-api-headers
     WebKit-forwarding-headers
)
