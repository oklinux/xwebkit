#pragma once

#include <libintl.h>

#ifndef GETTEXT_PACKAGE
#define GETTEXT_PACKAGE "WebKit"
#endif

#define _(String) gettext(String)
#define C_(Context, String) gettext(String)
#define N_(String) String
