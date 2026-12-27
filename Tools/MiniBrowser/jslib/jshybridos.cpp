/* 
 * Copyright (C) 2020, 2023 Beijing FMSoft Technologies Co., Ltd.
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 * 
 * Or,
 * 
 * As this component is a program released under LGPLv3, which claims
 * explicitly that the program could be modified by any end user
 * even if the program is conveyed in non-source form on the system it runs.
 * Generally, if you distribute this program in embedded devices,
 * you might not satisfy this condition. Under this situation or you can
 * not accept any condition of LGPLv3, you need to get a commercial license
 * from FMSoft, along with a patent license for the patents owned by FMSoft.
 * 
 * If you have got a commercial/patent license of this program, please use it
 * under the terms and conditions of the commercial license.
 * 
 * For more information about the commercial license and patent license,
 * please refer to
 * <https://hybridos.fmsoft.cn/blog/hybridos-licensing-policy/>.
 * 
 * Also note that the LGPLv3 license does not apply to any entity in the
 * Exception List published by Beijing FMSoft Technologies Co., Ltd.
 * 
 * If you are or the entity you represent is listed in the Exception List,
 * the above open source or free software license does not apply to you
 * or the entity you represent. Regardless of the purpose, you should not
 * use the software in any way whatsoever, including but not limited to
 * downloading, viewing, copying, distributing, compiling, and running.
 * If you have already downloaded it, you MUST destroy all of its copies.
 * 
 * The Exception List is published by FMSoft and may be updated
 * from time to time. For more information, please see
 * <https://www.fmsoft.cn/exception-list>.
 */ 

#define PLATFORM(HBD)   1

#include <stdio.h>
#include <string.h>

#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

#include <WebKit/WKGeometry.h>
#include <WebKit/WKView.h>
#include <WebKit/WKURL.h>
#include <WebKit/WKPage.h>
#include <wtf/text/WTFString.h>
#include <wtf/text/Base64.h>
#include <JavaScriptCore.h>
#include <glib.h>
#include "hibus.h"

JSValueRef testObj_test(JSContextRef ctx, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    printf("Yes,This is a testObj test Function!\n");
    return JSValueMakeBoolean(ctx,true);
}

JSValueRef testObj_gengyue(JSContextRef ctx, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    char buffer[64];
    JSType type = kJSTypeUndefined;
    double number;

    for(int i = 0; i < argumentCount; i++)
    {
        type = JSValueGetType(ctx, arguments[i]);
        switch(type)
        {
            case kJSTypeUndefined:
                printf("type is kJSTypeUndefined\n");
                break;
            case kJSTypeNull:
                printf("type is kJSTypeNull\n");
                break;
            case kJSTypeBoolean:
                printf("type is kJSTypeBoolean\n");
                break;
            case kJSTypeNumber:
                number = JSValueToNumber(ctx, arguments[i], NULL);
                printf("type is kJSTypeNumber: %lf\n", number);
                break;
            case kJSTypeString:
                memset(buffer, 0, 64);
                JSStringGetUTF8CString(JSValueToStringCopy(ctx, arguments[i], NULL), buffer, 64);
                printf("type is kJSTypeString: %s\n", buffer);
                break;
            case kJSTypeObject:
                printf("type is kJSTypeObject\n");
                break;
        }
    }

    return JSValueMakeBoolean(ctx, true);
}

JSValueRef signHibusData(JSContextRef ctx, JSObjectRef function, JSObjectRef thisObject, size_t argumentCount, const JSValueRef arguments[], JSValueRef* exception)
{
    JSValueRef retValue;

    if((int)argumentCount != 2)
        return JSValueMakeUndefined(ctx);

    if(JSValueGetType(ctx, arguments[0]) != kJSTypeString)
        return JSValueMakeUndefined(ctx);

    if(JSValueGetType(ctx, arguments[1]) != kJSTypeString)
        return JSValueMakeUndefined(ctx);


    char app_name[128];
    memset(app_name, 0, 128);
    JSStringGetUTF8CString(JSValueToStringCopy(ctx, arguments[0], NULL), app_name, 128);

    unsigned char data[4096];
    unsigned int data_length = 0;
    memset(data, 0, 4096);
    JSStringGetUTF8CString(JSValueToStringCopy(ctx, arguments[1], NULL), (char *)data, 4096);
    data_length = strlen((char *)data);

printf("========================================================== hibus sign data: app is %s, data is %s\n", app_name, data);
    unsigned int length = 0;
    unsigned char * sign = NULL;

    if(hibus_sign_data((const char *)app_name, data, data_length, &sign, &length))
        return JSValueMakeUndefined(ctx);
    else
    {
        String encode = base64EncodeToString((const void*)sign, length, Base64EncodePolicy::DoNotInsertLFs);
        JSStringRef retString = JSStringCreateWithUTF8CString((char *)encode.characters8());
        retValue = JSValueMakeString(ctx, retString);
        JSStringRelease(retString);
        free(sign);
printf("========================================================== hibus sign data is %s\n", encode.characters8());
    }

    return retValue;
}


JSStaticFunction hybridosObjFunc[] = {
    { "test", testObj_test, kJSPropertyAttributeNone | kJSPropertyAttributeDontDelete },
    { "gengyue", testObj_gengyue, kJSPropertyAttributeNone | kJSPropertyAttributeDontDelete },
    { "signHibusData", signHibusData, kJSPropertyAttributeNone | kJSPropertyAttributeDontDelete },
    { 0, 0, 0 }
};

extern "C" bool JS_HybridOS_Create(JSGlobalContextRef globalContext)
{
    JSClassDefinition testObjClassDefinition =
    {
        0,                      // version
        kJSClassAttributeNone,  // attributes
        "hybridosClass",        // className
        0,                      // parentClass
        0,                      // staticValues
        hybridosObjFunc,        // staticFunctions
        0,                      // Initialize
        0,                      // Finalize
        0,                      // has Property
        0,                      // get Property
        0,                      // set Property
        0,                      // deleteProperty
        0,                      // getPropertyNames
        0,                      // callAsFunction
        0,                      // hasInstance
        0,                      // callAsConstructor
        0                       // convertToType
    };

    // 获得实例的全局对象
    JSObjectRef globalObject = JSContextGetGlobalObject(globalContext);

    // hybridos属性名
    JSStringRef jsObjName  = JSStringCreateWithUTF8CString("hybridos");

    // 判断hybridos属性是否存在
    JSValueRef hybridos = JSObjectGetProperty(globalContext, globalObject, jsObjName, NULL);
    JSType type = JSValueGetType(globalContext, hybridos);
    if(type == kJSTypeUndefined)
    {
        // 创建一个类
        JSClassRef hybridosClass = JSClassCreate(&testObjClassDefinition);
    
        // 给该类创建一个对象
        JSObjectRef hybridosObj = JSObjectMake(globalContext, hybridosClass, NULL); 

        // 设置全局属性
        JSObjectSetProperty(globalContext, globalObject, jsObjName, hybridosObj, kJSPropertyAttributeNone | kJSPropertyAttributeDontDelete, 0);
    }

    JSStringRelease(jsObjName);

    return true;
}

bool JS_HybridOS_Remove(JSGlobalContextRef globalContext)
{
//    JSClassRelease(hybridosClass);
    return true;
}
