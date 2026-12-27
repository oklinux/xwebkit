/* 
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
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

#include "config.h"
#include "PrinterListGtk.h"

#if HAVE(GTK_UNIX_PRINTING)

#include <gtk/gtkunixprint.h>

namespace WebKit {

PrinterListGtk* PrinterListGtk::s_sharedPrinterList = nullptr;

RefPtr<PrinterListGtk> PrinterListGtk::getOrCreate()
{
    if (s_sharedPrinterList)
        return s_sharedPrinterList->isEnumeratingPrinters() ? nullptr : s_sharedPrinterList;

    return adoptRef(new PrinterListGtk);
}

PrinterListGtk::PrinterListGtk()
    : m_defaultPrinter(nullptr)
    , m_enumeratingPrinters(true)
{
    ASSERT(!s_sharedPrinterList);
    s_sharedPrinterList = this;
    gtk_enumerate_printers([](GtkPrinter* printer, gpointer) -> gboolean {
        ASSERT(s_sharedPrinterList);
        s_sharedPrinterList->addPrinter(printer);
        return FALSE;
    }, nullptr, nullptr, TRUE);
    m_enumeratingPrinters = false;
}

PrinterListGtk::~PrinterListGtk()
{
    ASSERT(s_sharedPrinterList);
    s_sharedPrinterList = nullptr;
}

void PrinterListGtk::addPrinter(GtkPrinter* printer)
{
    m_printerList.append(printer);
    if (gtk_printer_is_default(printer))
        m_defaultPrinter = printer;
}

GtkPrinter* PrinterListGtk::findPrinter(const char* printerName) const
{
    for (auto& printer : m_printerList) {
        if (!strcmp(printerName, gtk_printer_get_name(printer.get())))
            return printer.get();
    }
    return nullptr;
}

} // namespace WebKit

#endif // HAVE(GTK_UNIX_PRINTING)
