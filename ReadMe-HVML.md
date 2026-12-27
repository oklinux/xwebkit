# Readme for HVML extension

[TOC]

## Notes

1. New cmake configuration option `ENABLE_HVML_ATTRS`, enabled by default.

1. Build with debug and developer mode

```bash
$ Tools/Scripts/build-webkit --gtk --debug --makeargs="-j2"

$ Tools/Scripts/run-webkit-tests --debug fast/dom/HVMLAttr/hvml-handle-getelement.html
```

## Using Gtk3 and Soup2

Commands to make and install WebKit2GTK release to system (Using Gtk3 and Soup2):

```bash
$ mkdir -p WebKitBuild/Release && cd WebKitBuild/Release
$ cmake ../.. -DPORT=GTK -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_GAMEPAD=OFF -DENABLE_INTROSPECTION=OFF -DUSE_SOUP2=ON -DUSE_WPE_RENDERER=OFF -DUSE_LCMS=OFF -GNinja
$ ninja -j2
$ sudo ninja install
```

## Using Gtk4 and Soup3

Commands to make and install WebKit2GTK release to system (Using Gtk4 and Soup3):

```bash
$ mkdir -p WebKitBuild/Release && cd WebKitBuild/Release
$ cmake ../.. -DPORT=GTK -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_GAMEPAD=OFF -DENABLE_INTROSPECTION=OFF -DUSE_SOUP3=ON -DUSE_WPE_RENDERER=OFF -DUSE_LCMS=OFF -GNinja
$ ninja -j2
$ sudo ninja install
```

You may need to install the following packages on Ubuntu:

- libenchant
- libsoup2/libsoup3
- gperf
- git-svn

## Using MiniGUI and Soup2

Commands to make and install WebKit2HBD release to system (Using MiniGUI and Soup2):

```console
$ mkdir -p WebKitBuild/HBDRelease && cd WebKitBuild/HBDRelease
$ cmake ../.. -GNinja -DPORT=HBD -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_RSQL=OFF -DENABLE_NOTIFICATIONS=OFF -DENABLE_NETSCAPE_PLUGIN_API=OFF -DENABLE_PDFKIT_PLUGIN=OFF -DENABLE_BUBBLEWRAP_SANDBOX=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DUSE_SOUP2=ON -DENABLE_GAMEPAD=OFF -DENABLE_INTROSPECTION=OFF -DUSE_LCMS=OFF
$ ninja -j2
$ sudo ninja install
```

## Using macPorts and Gtk3

1) Comment the following line in `OptionsCommon.cmake`:

```cmake
# option(USE_APPLE_ICU "Use Apple's internal ICU" ${APPLE})
```

2) Run the following commands:

```console
$ mkdir -p WebKitBuild/GTKRelease && cd WebKitBuild/GTKRelease
$ cmake ../.. -GNinja -DPORT=GTK -DCMAKE_BUILD_TYPE=Release -DENABLE_GAMEPAD=OFF -DENABLE_INTROSPECTION=OFF -DUSE_SOUP2=OFF -DUSE_WPE_RENDERER=OFF -DUSE_LCMS=OFF -DUSE_LIBNOTIFY=OFF -DUSE_SYSTEMD=OFF
$ ninja -j4
$ sudo ninja install
```

## Packaging Source Tarball

1. Commands to package source tarball:

```console
$ cd <building-top-directory>
$ cmake --build . --target package_source
```

