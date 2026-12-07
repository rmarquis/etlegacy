/*
 * Wolfenstein: Enemy Territory GPL Source Code
 * Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company.
 *
 * ET: Legacy
 * Copyright (C) 2012-2024 ET:Legacy team <mail@etlegacy.com>
 *
 * This file is part of ET: Legacy - http://www.etlegacy.com
 *
 * ET: Legacy is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * ET: Legacy is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with ET: Legacy. If not, see <http://www.gnu.org/licenses/>.
 *
 * In addition, Wolfenstein: Enemy Territory GPL Source Code is also
 * subject to certain additional terms. You should have received a copy
 * of these additional terms immediately following the terms and conditions
 * of the GNU General Public License which accompanied the source code.
 * If not, please request a copy in writing from id Software at the address below.
 *
 * id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.
 */
/**
 * @file g_sotabot_interface.h
 * @brief Game-side glue of the SOTA bot library (FEATURE_SOTABOT).
 *
 * The library is a C-ABI shared object loaded at runtime (etbot/sotabot_abi.h,
 * vendored). Every hook here is a sibling of an Omni-Bot hook, never shared
 * with it: either system can be removed without touching the other.
 */

#ifndef INCLUDE_G_SOTABOT_INTERFACE_H
#define INCLUDE_G_SOTABOT_INTERFACE_H

#ifdef FEATURE_SOTABOT

// lifecycle (g_main.c, g_svcmds.c)
void Sotabot_Interface_Init(void);
void Sotabot_Interface_Shutdown(void);
void Sotabot_Interface_Update(void);
void Sotabot_Interface_ConsoleCommand(void);

// event feed (docs/design/integration.md §6)
void Sotabot_Event_ClientConnected(int clientNum, qboolean isBot);
void Sotabot_Event_ClientDisconnected(int clientNum);
void Sotabot_Event_Obituary(gentity_t *victim, gentity_t *killer, int meansOfDeath);
void Sotabot_Event_Damage(gentity_t *target, gentity_t *attacker, int damage);
void Sotabot_Event_Revive(gentity_t *revived, gentity_t *medic);
void Sotabot_Event_ClientEvent(gentity_t *ent, int event, int eventParm);
void Sotabot_Event_Explosion(gentity_t *missile, gentity_t *hit, const vec3_t origin);
void Sotabot_Event_Voice(gentity_t *speaker, const char *id);
void Sotabot_Event_ScriptTrigger(gentity_t *ent, const char *eventStr, const char *params);

#endif // FEATURE_SOTABOT

#endif // INCLUDE_G_SOTABOT_INTERFACE_H
