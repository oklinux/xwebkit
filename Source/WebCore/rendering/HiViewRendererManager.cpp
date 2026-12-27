/* 
 * Copyright (C) 2019 ~ 2020, Beijing FMSoft Technologies Co., Ltd.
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

#include <dlfcn.h>
#include "config.h"
#include "HiViewCanvas.h"
#include "HiViewRendererManager.h"
#include "HiViewContext.h"
#include "WatchfaceRender.h"

#define BASE_HIVIEW_RENDERER_DIR "/opt/view-renderers/"

void default_initialize(HVIEW, HCONTEXT)
{
}

int default_create(HVIEW, HCONTEXT, int*)
{
    return INVALID_MODE;
}

void default_render(HVIEW, HCONTEXT, float, float, float, float)
{
}

int default_preRender(HVIEW, HCONTEXT)
{
    return 1;
}

void default_postRender(HVIEW, HCONTEXT)
{
}

void default_destroy(HVIEW, HCONTEXT)
{
}

void default_terminate(HVIEW, HCONTEXT)
{
}

void default_onParamChange(HVIEW, HCONTEXT, const char*, const char*)
{
}

void default_onAttributeChange(HVIEW, HCONTEXT, const char*, const char*)
{
}


HiViewRendererManager::HiViewRendererManager()
    : initializeRenderer(default_initialize)
    , createRenderer(default_create)
    , renderRenderer(default_render)
    , preRenderRenderer(default_preRender)
    , postRenderRenderer(default_postRender)
    , destroyRenderer(default_destroy)
    , terminateRenderer(default_terminate)
    , onParamChangeRenderer(default_onParamChange)
    , onAttributeChangeRenderer(default_onAttributeChange)
    , view(INVALID_HANDLE)
    , context(INVALID_HANDLE)
    , mode(INVALID_MODE)
    , activeModeIntervalMs(DEFAULT_INTERVAL)
    , handle(NULL)
{
}

HiViewRendererManager::~HiViewRendererManager()
{
    reset();
}

void HiViewRendererManager::loadDefaultRenderer()
{
    this->initializeRenderer = default_initialize;
    this->createRenderer = default_create;
    this->renderRenderer = default_render;
    this->preRenderRenderer = default_preRender;
    this->postRenderRenderer = default_postRender;
    this->destroyRenderer = default_destroy;
    this->terminateRenderer = default_terminate;
    this->onParamChangeRenderer = default_onParamChange;
    this->onAttributeChangeRenderer = default_onAttributeChange;
}

void HiViewRendererManager::reset()
{
    this->mode = INVALID_MODE;
    this->activeModeIntervalMs = DEFAULT_INTERVAL;
    loadDefaultRenderer();
    if (this->handle)
    {
        dlclose(this->handle);
        this->handle = NULL;
    }
}

bool HiViewRendererManager::loadRendererLib(const char* path)
{
    fprintf(stderr, "loadRendererLib : %s\n", path);
    if (!path)
        return false;

    this->handle = dlopen(path, RTLD_LAZY);
    if (!this->handle)
    {
        fprintf(stderr, "Could not dlopen : %s\n", dlerror());
        this->handle = NULL;
        return false;
    }

    this->initializeRenderer = (initialize_func)dlsym(this->handle, "initialize");
    if (!this->initializeRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }

    this->createRenderer = (create_func)dlsym(this->handle, "create");
    if (!this->createRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }

    this->renderRenderer = (render_func)dlsym(this->handle, "render");
    if (!this->renderRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }

    this->preRenderRenderer = (pre_render_func)dlsym(this->handle, "pre_render");
    if (!this->preRenderRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }


    this->postRenderRenderer = (post_render_func)dlsym(this->handle, "post_render");
    if (!this->postRenderRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }

    this->destroyRenderer = (destroy_func)dlsym(this->handle, "destroy");
    if (!this->destroyRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }

    this->terminateRenderer = (terminate_func)dlsym(this->handle, "terminate");
    if (!this->terminateRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->reset();
        return false;
    }

    this->onParamChangeRenderer = (on_param_change_func)dlsym(this->handle, "on_param_change");
    if (!this->onParamChangeRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->onParamChangeRenderer = default_onParamChange;
    }

    this->onAttributeChangeRenderer = (on_param_change_func)dlsym(this->handle, "on_attribute_change");
    if (!this->onAttributeChangeRenderer)
    {
        fprintf(stderr, "Could not dlsym : %s\n", dlerror());
        this->onAttributeChangeRenderer = default_onAttributeChange;
    }

    return true;
}

bool HiViewRendererManager::loadRenderer(String type, String design, String vendor)
{
    StringBuilder sb;
    sb.append(BASE_HIVIEW_RENDERER_DIR);
    sb.append("views.");

    if (vendor.isEmpty())
        sb.append("default");
    else
        sb.append(vendor);
    sb.append("/");


    if (type.isEmpty() || equalLettersIgnoringASCIICase(type, "default"))
    {
        this->loadDefaultRenderer();
        return false;
    }

    sb.append("lib");
    sb.append(type);
    sb.append("-");
    if (!design.isEmpty())
    {
        StringBuilder sbb;
        sbb.append(sb.toString());
        sbb.append(design);
        sbb.append(".so");
        if (loadRendererLib(sbb.toString().utf8().data()))
        {
            return true;
        }
    }

    sb.append("default");
    sb.append(".so");
    if (loadRendererLib(sb.toString().utf8().data()))
    {
        return true;
    }

    this->loadDefaultRenderer();
    return false;
}

