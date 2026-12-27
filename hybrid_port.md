## 替换图形栈，并编译成功

淑明写一下具体操作过程



## 修改编译脚本，引入目标平台

- 修改Tools/Scripts/update-webkithbd-libs-fmsoft

```c
# cp Tools/Scripts/update-webkitgtk-libs-fmsoft Tools/Scripts/update-webkithbd-libs-fmsoft
# vim Tools/Scripts/update-webkithbd-libs-fmsoft
	change "--gtk" to "--hbd"
```

- 修改Tools/Scripts/update-webkit-libs-jhbuild-fmsoft，对应gtk选项，加入hbd选项；
- 修改Tools/jhbuild/jhbuild-wrapper，，对应gtk选项，加入hbd选项；
- 拷贝Tools/gtk到/Tools/hbd，并修改里面文件内容。

以上修改见代码，可和gtk部分进行对比。



## 修改相应的cmake文件，并编译成功

方法：

- 从源代码根目录中的CMakeLists.txt文件开始，逐行分析，理清全部编译选项对应的目录；
- 在每个对应的目录中，以--gtk为蓝本，修改CMakeLists.txt文件和对应的PlatformGTK.cmake、SourceGTK.txt文件；
- 修改规则为：无论是文件内容，还是文件名，GTK修改为HBD，gtk修改为gbd，同时根据内容，对选项的变化作出调整；
- 通过逐条注释的方式，逐个目录单独编译，并通过；
- 全部编译成功，并可用新的图形栈跑起来；
- 最终运行命令为：./Tools/Scripts/run-minibrowser --hbd --debug --no-media-source --no-video --no-web-audio
- 最终目的：使用--hbd指定目标平台，使用新的图形栈，使用gtk消息和窗口管理机制的浏览器；
- 后继工作：将gtk的消息和窗口管理部分，替换为HybridOS部分。

```c
./hiwebkit
    |-- CMakeLists.txt		// 加入了HBD选项，改完。加入Source、Tools、PerformanceTests目录，包含WebKitCommon.camke
    |-- Source
    |   |-- CMakeLists.txt	// 无需修改。加入ThirdParty/capstone、ThirdParty/ANGLE、ThirdParty/gtest、ThirdParty/openvr、			  	  |   |                   // ThirdParty/xdgmime、ThirdParty/libwebrtc、JavaScriptCore、WebCore、WebKitLegacy、WebKit、WebDriver、     |   |                   // bmalloc、WTF，包含PlatformHBD.camke
    |   |-- PlatformHBD.cmake	// 直接拷贝PlatformGTK.cmake。修改待完。包含GtkDoc.cmake、WebKitDist.cmake，加入core/platform/hbd/po，
    |	|						// 由于工作原理不清楚，暂时把Document部分注释掉。修改了HBD相关变量名称、路径、版本号。但是有关DOC部分、GDK相关库
    |	|						// 部分没有修改。
    |   |-- cmake
    |   |   |-- WebKitCommon.camke			// 不需要改动。包含了若干cmake，其中有OptionHBD.cmake
    |   |   |-- GtkDoc.cmake				// 在上一级PlatformHBD.cmake注释了，以后恢复
    |   |   |-- WebKitDist.cmake			// 不需要修改
    |   |   |-- WebKitPackaging.cmake		// 修改完毕。添加hbd文件名pattern
    |   |   |-- WebKitMacros.cmake			// 修改完毕。添加在平台为APPLE时，添加不为HBD
    |   |   |-- WebKitFS.cmake				// 不需要修改
    |   |   |-- WebKitCCache.cmake			// 不需要修改
    |   |   |-- WebKitCompilerFlags.cmake	// 不需要修改。编译MINIGUI时，是否需要添加选项，待验证
    |   |   |-- WebKitFeatures.cmake		// 不需要修改
    |   |   |-- OptionsCommon.cmake			// 修改完毕。设置安装目录
    |   |   |-- OptionsHBD.cmake			// 直接从OptionGTK.cmake拷贝而来。由于现在暂时依然需要GTK，
    |	|	
    |	|-- ThirdParty
    |	|	|-- ANGLE
    |	|		|-- PlatformHBD.cmake		// 修改完，待检验
    |	|
    |	|-- JavaScriptCore
    |	|	|-- CMakeLists.txt				// 无需修改
    |	|	|-- PlatformHBD.cmake			// 拷贝自PlatformGTK.cmake
    |	|	|-- SourceHBD.txt				// 拷贝自SourceGTK.txt，无需修改，但是否正确需要验证
    |	|	|-- javascriptcorehbd.pc.in		// 拷贝自javascriptcoregtk.pc.in，已经修改，待验证
    |	|	|-- shell
    |	|		|-- CMakeLists.txt			// 无需修改
    |	|		|-- PlatformHBD.cmake		// 拷贝自PlatformGTK.cmake，目前看无需修改
    |	|
    |	|-- WebDriver
    |	|	|-- CMakeLists.txt				// 无需修改
    |	|	|-- PlatformHBD.cmake			// 拷贝自PlatformGTK.cmake，修改完毕
    |	|	|-- hbd							// 拷贝自gtk目录
    |	|		|-- WebDriverServiceHbd.cpp	// 拷贝自WebDriverServiceGtk.cpp，通过JSON格式获得系统特征，需要具体跟踪修改
    |	|
    |	|-- bmalloc							// 无需修改
    |	|
    |	|-- WTF
    |	|	|-- wtf
    |	|		|-- PlatformHBD.cmake		// 拷贝自gtk，无需修改
    |	|
    |	|-- WebKitLegacy					// 无需修改
    |	|
	|   |-- Tools
    |	|	|-- CMakeLists.txt					// 暂时去掉对TestWebKitAPI的编译
    |	|	|-- PlatformHBD.cmake				// 拷贝自PlatformGTK.cmake，已经修改。暂时去掉了除了Minibrowser之外的其他部分的编译
    |	|	|-- MiniBrowser
    |	|	|	|-- hbd							// 拷贝自gtk
    |	|	|		|-- CMakeLists.txt			// 已经修改，目前在没有引入minigui图形部分前，依然保留对gtk库的引用
    |	|	|		|-- 其他文件				 // 根据minigui需要重写
    |	|
    |	|-- PerformanceTests					// 目前看无需修改任何
    |	|
    |	|-- WebKit
    |	|	|-- CMakeLists.txt					// 目前看无需修改，注意里面的WebKit_MESSAGES_IN_FILES，message.in在这里处理
    |	|	|-- InspectorGResources.cmake		// 目前看无需修改，里面是对js文件的操作。这些js文件的具体作用目前不明
    |	|	|-- PlatformHBD.cmake				// 拷贝自PlatformGTK.cmake。修改完毕。关于GTK3 PluginProcess、DOC部分，应该有错误
    |	|	|-- SourceHBD.txt					// 已经修改
    |	|	|-- Share
    |	|	|	|-- hbd							// 拷贝自gtk
    |	|	|	|-- API
    |	|	|		|-- c
    |	|	|			|-- hbd						// 拷贝自gtk
    |	|	|-- WebProcess
    |	|	|	|-- InjectedBundle
    |	|	|	|	|--API
    |	|	|	|		|-- hbd					// 拷贝自gtk
    |	|	|	|		|-- glib
    |	|	|	|			|-- WebKitInjectedBundleMain.cpp
    |	|	|	|-- WebPage
    |	|	|	|	|-- hbd						// 拷贝自gtk
    |	|	|	|-- WebCoreSupport
    |	|	|	|	|-- hbd						// 拷贝自gtk
    |	|	|	|-- hbd							// 拷贝自gtk
    |	|	|-- UIProcess
    |	|	|	|-- API
    |	|	|	|	|-- hbd						// 拷贝自gtk
    |	|	|	|	|-- C
    |	|	|	|		|-- hbd					// 拷贝自gtk
    |	|	|	|-- Automation
    |	|	|	|	|-- hbd						// 拷贝自gtk
    |	|	|	|-- hbd							// 拷贝自gtk
    |	|	|	|-- Plugins
    |	|	|		|-- hbd						// 拷贝自gtk
    |	|	|-- hbd								// 拷贝自gtk
    |	|		|-- webkit2hbd.pc.in			// 已经修改。依赖库需要最后去掉gtk部分
    |	|		|-- webkit2hbd-web-extension.pc.in	// 已经修改。依赖库需要最后去掉gtk部分
    |	|
    |	|-- WebCore
    |	|	|-- CMakeLists.txt					// 目前看无需修改，注意里面的WebKit_MESSAGES_IN_FILES，message.in在这里处理
    |	|	|-- PlatformHBD.cmake				// 拷贝自PlatformGTK.cmake。修改完毕。里面有css和js部分，修改时注意为什么
    |	|	|-- SourceHBD.txt					// 已经修改。里面有accessibility/atk，编译时注意其内容是啥
    |	|   |-- platform
    |	|	|	|-- hbd							// 拷贝自同级的gtk。需要修改
    |	|	|	|	|-- po
    |	|	|	|		|-- CMakeLists.txt		// 需要修改，未改变
    |	|	|   |-- graphics
    |	|	|       |-- hbd						// 拷贝自gtk
    |	|	|-- PAL
    |	|	|	|-- pal
    |	|	|		|-- system
    |	|	|		|	|-- hbd					// 拷贝自gtk
    |	|	|		|-- PlatformHBD.cmake		// 拷贝自gtk
    |	|	|-- page
    |	|	|   |-- hbd							// 拷贝自gtk
    |	|	|-- editing
    |	|	|   |-- hbd							// 拷贝自gtk
```

有以下注意事项：

- CMakeLists.txt只到二级目录，也就是说更深级别的目录编译，依靠的是cmake文件，或者source文件中的包含关系；
- 修改hbd中的文件，包含增加、删除、改名等，都要修改二级目录中的PlatformHBD.cmake或者SourceHBD.txt；
- 在此阶段，不涉及到任何源文件的修改。



## WebCore去掉gtk、gdk的依赖

- 修改Tools/CMakeLists.txt，去掉TestWebKitAPI目录下的各种test代码。test代码移植工作量太大，目前暂时不考虑：

```cmake
#if (ENABLE_API_TESTS)
#    add_subdirectory(TestWebKitAPI)
#endif ()
```

- 修改Tools/PlatformHBD.cmake，去掉其他目录下的各种test代码，仅保留MiniBrowser的编译：

```cmake
#if (DEVELOPER_MODE)
#    add_subdirectory(WebKitTestRunner)
#    add_subdirectory(ImageDiff)

#    if (ENABLE_API_TESTS)
#        add_subdirectory(TestWebKitAPI/glib)
#    endif ()

#    if (ENABLE_NETSCAPE_PLUGIN_API)
#        add_subdirectory(DumpRenderTree/TestNetscapePlugIn)
#    endif ()
#endif ()
```

- 去掉GTK、GDK库的支持：