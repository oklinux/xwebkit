/*
 * Copyright (C) 2012 Igalia S.L.
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
 */
#pragma once

#include <WebCore/SerializedScriptValue.h>
#include "WebKitJavascriptResult.h"

WebKitJavascriptResult* webkitJavascriptResultCreate(WebCore::SerializedScriptValue&);
