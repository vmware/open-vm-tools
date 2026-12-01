/*********************************************************
 * Copyright (c) 2026 Broadcom. All Rights Reserved.
 * The term "Broadcom" refers to Broadcom Inc. and/or its subsidiaries.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published
 * by the Free Software Foundation version 2.1 and no later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the Lesser GNU General Public
 * License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin St, Fifth Floor, Boston, MA  02110-1301 USA.
 *
 *********************************************************/

/*
 * From https://zserge.com/jsmn.html
 */

/*
 * The jsmn version 1.1.0 is a single-header, header-only library.  The
 * the parser code is contained in the jsmn.h header file.  Simply include
 * "jsmn.h" into a C or C++ source file.
 *
 * To avoid duplicate code and multiple symbols when multiple source files
 * include "jsmn.h", define a 'JSMN_HEADER' macro in every file that uses
 * jsmn include for declarations only.
 * 
 * A header file "jsmn_decl.h" has been added to Broadcom source to do
 * just that.  Include "jsmn_decl.h" instead  of "jsmn.h" when only
 * the declarations are needed.
 */

#include "jsmn.h"

