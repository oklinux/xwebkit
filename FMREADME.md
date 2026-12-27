# HiWebKit

## Introduction

WebKit is a cross-platform web browser engine. On iOS and macOS, it powers Safari, Mail, iBooks, and many other applications.

HiWebKit derived from WebKit is the essential of HybridOS. HybridOS is an open source  project for IoT devices, includes a software protocol stack (such as MQTT, WebSocket, HTTP and so on),  a serial of implementation for security and cloudy computing, and several link modes for connection to other device, 4G, Wi-Fi, Bluetooth as examples.

HybridOS is based on HiWebKit. HiWebKit is not only a browser, but also a new develop mode for IoT software development. In our plan, HiWebKit is the implementation of HybridOS, a platform for IoT software running on, with APIs HiWebKit provides.

In this stage, we extends HTML and CSS standards to meet the need of IoT software, especially for embedded system. The Roadmap of HiWebKit is described in next chapter in details.

## Roadmap

1. Implement new tags and new properties in HVML (our version of HTML),  May, 2020;
2. Port MiniGUI 5.0 to HiWebKit, instead of GTK,  July, 2020;
3. Develop software protocol stack to integrate into HiWebKit, Sep, 2020;
4. Add new technology for Security, Oct, 2020;
5. Distribute first version of HybridOS for test, Nov, 2020.

## New Features

In this stage, HiWebKit has some new features as below:

1. A method to localize HVML content without any scripts running on servers;
2. A method to extend complex controls in HVML;
3. A method to bind HVML attribution or content to mutation of other nodes;
4. A method to create local contents dynamically;
5. A method to query database in HiWebKit;
6. A method to get command result in HiWebKit;
7. Some creative new controls, wheel, stripped and spin controls are inclusive.

## How to Compile HiWebKit

### System Requirement

- About 35G free space in hard disk;
- 8G or above system memory;
- Ubuntu 18.04 or highter;
- gcc 7.5 at least is required.

### Assumption

Because of dependency of libraries, if you build HiWebKit with your current environment, perhaps some unpredictable errors will be met. So I have to assume, now you build HiWebKit in a computer with Ubuntu 18.04 (either desktop or server version) distribution, and have not installed any other software.

### Getting the Code

Enter a directory, in which you have enough permission to create folders and files, and run the following command to get HiWebKit source code:

```
# sudo apt-get install git
# sudo apt-get install libmysqlclient-dev
# git clone git4os@gitlab.fmsoft.cn:hybridos/hiwebkit.git
```

It will take you about several hours for downloading, depend on the speed of your network, and the total package is about 8.0G. To be patient.

### Check dependency and install package

Run the command below to check whether dependent packages had installed, which will be used during compile.

```
# cd hiwebkit
# git checkout dev
# ./Tools/gtk/install-dependencies
```

I am sure, many packages' name will be displayed on the screen, and the last line is :

```
The following packages will be REMOVED:
0 upgraded, 489 newly installed, 1 to remove and 0 not upgraded.
Need to get 201 MB of archives.
After this operation, 892 MB of additional disk space will be used.
Do you want to continue? [Y/n]
```

The numbers in this message will be different depend on different Ubuntu distributions. Without any doubt, press "Y".

### Download and build all JHBuild modules

HiWebKit uses many softwares and libraries, such as meson, ninja, gstreamer. Unfortunately, HiWebKit believes nothing, but codes. So in this step, download these packages and build them with the command:

```
# ./Tools/Scripts/update-webkitgtk-libs-fmsoft
```

It will take you about over 40 minutes. Be patient again.

### Install some packages for final step

Now, you have to install some other packages necessary, download the source code and compile them. So you have to enter other directory, run command below:

```
# sudo apt-get install libcap-dev ruby-all-dev
# git clone https://github.com/projectatomic/bubblewrap
# cd bubblewrap
# ./autogen.sh
# make
# sudo make install
# sudo cp /usr/local/bin/bwrap /usr/bin/bwrap
```

The return to the directory hiwebkit to continue.

### Build hiWebKit

Run the command below to build HiWebKit debug version:

```
# ./Tools/Scripts/build-webkit-fmsoft --gtk --debug
```

This command is for HiWebKit release version:

```
# ./Tools/Scripts/build-webkit-fmsoft --gtk
```

You can add some building options to the command. Type the command below to get all options in detail:

```
# ./Tools/Scripts/build-webkit-fmsoft --gtk --help
```

As an example, if you want to support accelerated 2D Canvas, and use gcc option -j to accelerate compile processing, you can use command:

```
# ./Tools/Scripts/build-webkit-fmsoft --gtk --makeargs="-j4" --accelerated-2d-canvas --debug
```

### Run HiWebKit

After about 2 hours effort, you can get HiWebKit with command:

```
# ./Tools/Scripts/run-minibrowser --gtk
```

## FAQ

I am not sure, in the last step whether you meet the error:

```
../../Tools/TestWebKitAPI/Tests/WebKit/DOMWindowExtensionNoCache_Bundle.cpp:31:10: fatal error: WebKit/WKBundleDOMWindowExtension.h: No such file or directory
 #include <WebKit/WKBundleDOMWindowExtension.h>
```

I do not know why this error occurs. It will happens in some computers, but some not.  But I know how to solve this problem when it appears. When build debug version, use the command:

```
# cp Source/WebKit/WebProcess/InjectedBundle/API/c/WKBundleDOMWindowExtension.h ./WebKitBuild/Debug/DerivedSources/ForwardingHeaders/WebKit/
```

If release version, use the command:

```
# cp Source/WebKit/WebProcess/InjectedBundle/API/c/WKBundleDOMWindowExtension.h ./WebKitBuild/Release/DerivedSources/ForwardingHeaders/WebKit/
```

After copy the file to the right path, you can run your build command again.

Good Luck!
