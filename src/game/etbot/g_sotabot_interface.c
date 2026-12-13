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
 * @file g_sotabot_interface.c
 * @brief Game-side glue of the SOTA bot library (FEATURE_SOTABOT).
 *
 * Loads the library (a C-ABI shared object, etbot/sotabot_abi.h), hands it
 * the engine table, drives it every frame and feeds it the game's events.
 * The library sees ABI values only: weapons as SOTA_WEAPON_* ids, teams as
 * 1 Axis / 2 Allies, objectives as a typed inventory, hints as families.
 * The glue carries true values; fairness is the library's (its Perception).
 *
 * Design: docs/design/integration.md in the SOTA bot repository.
 */

#ifdef FEATURE_SOTABOT

#include "../g_local.h"
#include "../g_sotabot_interface.h"
#include "sotabot_abi.h"

#ifdef _WIN32
#include <windows.h>
typedef HMODULE sota_dll_t;
#define SOTA_DLOPEN(p)    LoadLibraryA(p)
#define SOTA_DLSYM(h, s)  ((void *)GetProcAddress((h), (s)))
#define SOTA_DLCLOSE(h)   FreeLibrary(h)
#else
#include <dlfcn.h>
typedef void *sota_dll_t;
#define SOTA_DLOPEN(p)    dlopen((p), RTLD_NOW | RTLD_LOCAL)
#define SOTA_DLSYM(h, s)  dlsym((h), (s))
#define SOTA_DLCLOSE(h)   dlclose(h)
#endif

#if defined(_WIN32)
#if defined(_WIN64)
#define SOTA_LIB_NAME "sotabot_et_x64.dll"
#else
#define SOTA_LIB_NAME "sotabot_et.dll"
#endif
#elif defined(__APPLE__)
#define SOTA_LIB_NAME "sotabot_et_mac.so"
#elif defined(__aarch64__)
#define SOTA_LIB_NAME "sotabot_et.aarch64.so"
#else
#define SOTA_LIB_NAME "sotabot_et.x86_64.so"
#endif

#define SOTA_GUID_PREFIX "SOTABOT"

extern vmCvar_t g_SotabotEnable;
extern vmCvar_t g_SotabotPath;
extern vmCvar_t g_SotabotPlaying;

static sota_dll_t              s_dll;
static const sota_library_api_t *s_api;
static qboolean                s_ready;

// Per bot: the slot is ours (we added it or adopted it by guid), and the
// buttons of the last input (edges: alternate fire is a weapon switch).
static qboolean     s_bot[MAX_CLIENTS];
static unsigned int s_prevButtons[MAX_CLIENTS];

// ---------------------------------------------------------------------------
// Teams and weapons
// ---------------------------------------------------------------------------

static int Sota_TeamToAbi(team_t team)
{
	switch (team)
	{
	case TEAM_AXIS:   return 1;
	case TEAM_ALLIES: return 2;
	default:          return 0;
	}
}

/**
 * Game weapon -> SOTA_WEAPON_*. Team variants collapse onto the ABI id of
 * their weapon (the two knives); a weapon's set or deployed mode (mortar,
 * mobile MG) reports as the weapon: the library tells them apart by stance
 * and by its own alternate-fire press. Scoped rifles and rifle grenades are
 * ids of their own, as the weapon HUD shows them.
 */
static int Sota_WeaponToAbi(int w)
{
	switch (w)
	{
	case WP_KNIFE:
	case WP_KNIFE_KABAR:            return SOTA_WEAPON_KNIFE;
	case WP_LUGER:                  return SOTA_WEAPON_LUGER;
	case WP_COLT:                   return SOTA_WEAPON_COLT;
	case WP_SILENCER:               return SOTA_WEAPON_LUGER_SILENCED;
	case WP_SILENCED_COLT:          return SOTA_WEAPON_COLT_SILENCED;
	case WP_AKIMBO_LUGER:           return SOTA_WEAPON_AKIMBO_LUGER;
	case WP_AKIMBO_COLT:            return SOTA_WEAPON_AKIMBO_COLT;
	case WP_AKIMBO_SILENCEDLUGER:   return SOTA_WEAPON_AKIMBO_LUGER_SILENCED;
	case WP_AKIMBO_SILENCEDCOLT:    return SOTA_WEAPON_AKIMBO_COLT_SILENCED;
	case WP_MP40:                   return SOTA_WEAPON_MP40;
	case WP_THOMPSON:               return SOTA_WEAPON_THOMPSON;
	case WP_STEN:
	case WP_MP34:                   return SOTA_WEAPON_STEN;
	case WP_FG42:                   return SOTA_WEAPON_FG42;
	case WP_FG42_SCOPE:             return SOTA_WEAPON_FG42_SCOPE;
	case WP_KAR98:                  return SOTA_WEAPON_KAR98;
	case WP_CARBINE:                // the Allied engineer's M1 (the library's "garand")
	case WP_GARAND:                 return SOTA_WEAPON_GARAND;
	case WP_K43:                    return SOTA_WEAPON_K43;
	case WP_GARAND_SCOPE:           return SOTA_WEAPON_GARAND_SCOPE;
	case WP_K43_SCOPE:              return SOTA_WEAPON_K43_SCOPE;
	case WP_GPG40:                  return SOTA_WEAPON_GPG40;
	case WP_M7:                     return SOTA_WEAPON_M7;
	case WP_PANZERFAUST:            return SOTA_WEAPON_PANZERFAUST;
	case WP_BAZOOKA:                return SOTA_WEAPON_BAZOOKA;
	case WP_FLAMETHROWER:           return SOTA_WEAPON_FLAMETHROWER;
	case WP_MOBILE_MG42:
	case WP_MOBILE_MG42_SET:        return SOTA_WEAPON_MOBILE_MG42;
	case WP_MOBILE_BROWNING:
	case WP_MOBILE_BROWNING_SET:    return SOTA_WEAPON_MOBILE_BROWNING;
	case WP_MORTAR:
	case WP_MORTAR_SET:             return SOTA_WEAPON_MORTAR;
	case WP_MORTAR2:
	case WP_MORTAR2_SET:            return SOTA_WEAPON_MORTAR2;
	case WP_GRENADE_LAUNCHER:       return SOTA_WEAPON_GRENADE_AXIS;
	case WP_GRENADE_PINEAPPLE:      return SOTA_WEAPON_GRENADE_ALLIES;
	case WP_DYNAMITE:               return SOTA_WEAPON_DYNAMITE;
	case WP_LANDMINE:               return SOTA_WEAPON_LANDMINE;
	case WP_SATCHEL:                return SOTA_WEAPON_SATCHEL;
	case WP_SATCHEL_DET:            return SOTA_WEAPON_SATCHEL_DETONATOR;
	case WP_SMOKE_MARKER:           return SOTA_WEAPON_SMOKE_MARKER;
	case WP_SMOKE_BOMB:             return SOTA_WEAPON_SMOKE_BOMB;
	case WP_BINOCULARS:             return SOTA_WEAPON_BINOCULARS;
	case WP_MEDIC_SYRINGE:          return SOTA_WEAPON_SYRINGE;
	case WP_MEDKIT:                 return SOTA_WEAPON_MEDKIT;
	case WP_MEDIC_ADRENALINE:       return SOTA_WEAPON_ADRENALINE;
	case WP_AMMO:                   return SOTA_WEAPON_AMMO_PACK;
	case WP_PLIERS:                 return SOTA_WEAPON_PLIERS;
	case WP_DUMMY_MG42:             return SOTA_WEAPON_MOUNTED_MG;
	default:                        return SOTA_WEAPON_NONE;
	}
}

/** The weapon a client holds as the ABI sees it: a mounted gun is MOUNTED_MG. */
static int Sota_HeldWeapon(gentity_t *ent)
{
	if (BG_PlayerMounted(ent->client->ps.eFlags))
	{
		return SOTA_WEAPON_MOUNTED_MG;
	}
	return Sota_WeaponToAbi(ent->client->ps.weapon);
}

/**
 * SOTA_WEAPON_* -> the game weapon to select: the one the client holds when
 * it already maps to the id (a set mortar stays set), else a carried weapon
 * mapping to it, the base mode before its alternate. WP_NONE if not carried.
 */
static int Sota_WeaponFromAbi(gentity_t *ent, int id)
{
	playerState_t *ps = &ent->client->ps;
	int           w, alt = WP_NONE;

	if (id < 0 || id >= SOTA_WEAPON_COUNT)
	{
		return WP_NONE;
	}
	if (Sota_WeaponToAbi(ps->weapon) == id)
	{
		return ps->weapon;
	}
	for (w = WP_KNIFE; w < WP_NUM_WEAPONS; w++)
	{
		if (!COM_BitCheck(ps->weapons, w) || Sota_WeaponToAbi(w) != id)
		{
			continue;
		}
		if (GetWeaponTableData(w)->type & (WEAPON_TYPE_SET | WEAPON_TYPE_SCOPED))
		{
			alt = w;
			continue;
		}
		return w;
	}
	return alt;
}

// ---------------------------------------------------------------------------
// Engine table (game -> library)
// ---------------------------------------------------------------------------

static int Sota_TimeMs(void)
{
	return level.time;
}

static void Sota_VecIn(sota_vec3_t v, vec3_t out)
{
	out[0] = v.x;
	out[1] = v.y;
	out[2] = v.z;
}

static sota_vec3_t Sota_VecOut(const vec3_t v)
{
	sota_vec3_t out;

	out.x = v[0];
	out.y = v[1];
	out.z = v[2];
	return out;
}

/** SOTA_CONTENT_* -> game contents: SOLID is the world and its solids, BODY the players. */
static int Sota_MaskFromAbi(int mask)
{
	int contents = 0;

	if (mask & SOTA_CONTENT_SOLID)
	{
		contents |= MASK_SOLID | CONTENTS_PLAYERCLIP;
	}
	if (mask & SOTA_CONTENT_BODY)
	{
		contents |= CONTENTS_BODY | CONTENTS_CORPSE;
	}
	return contents ? contents : MASK_SOLID;
}

static sota_trace_result_t Sota_Trace(sota_vec3_t start, sota_vec3_t end, sota_vec3_t mins, sota_vec3_t maxs, int content_mask)
{
	trace_t             tr;
	vec3_t              s, e, mn, mx;
	sota_trace_result_t out;

	Sota_VecIn(start, s);
	Sota_VecIn(end, e);
	Sota_VecIn(mins, mn);
	Sota_VecIn(maxs, mx);
	trap_Trace(&tr, s, mn, mx, e, ENTITYNUM_NONE, Sota_MaskFromAbi(content_mask));

	out.hit           = tr.fraction < 1.0f || tr.startsolid;
	out.fraction      = tr.fraction;
	out.endpos        = Sota_VecOut(tr.endpos);
	out.normal        = Sota_VecOut(tr.plane.normal);
	out.surface_flags = 0;
	if (tr.surfaceFlags & (SURF_SKY | SURF_NOIMPACT))
	{
		out.surface_flags |= SOTA_SURF_SKY;
	}
	if (tr.surfaceFlags & SURF_LADDER)
	{
		out.surface_flags |= SOTA_SURF_LADDER;
	}
	out.entity_num = (out.hit && tr.entityNum < ENTITYNUM_MAX_NORMAL) ? tr.entityNum : -1;
	return out;
}

static int Sota_LifeState(gentity_t *ent)
{
	gclient_t *cl = ent->client;

	if (cl->sess.sessionTeam == TEAM_SPECTATOR || (cl->ps.pm_flags & PMF_LIMBO))
	{
		return SOTA_LIFE_LIMBO;
	}
	if (cl->ps.pm_type == PM_DEAD || cl->ps.stats[STAT_HEALTH] <= 0)
	{
		return (cl->ps.stats[STAT_HEALTH] <= GIB_HEALTH) ? SOTA_LIFE_GIBBED : SOTA_LIFE_DOWN;
	}
	return SOTA_LIFE_ALIVE;
}

static qboolean Sota_ClientValid(int i)
{
	gentity_t *ent;

	if (i < 0 || i >= level.maxclients)
	{
		return qfalse;
	}
	ent = &g_entities[i];
	return ent->inuse && ent->client && ent->client->pers.connected == CON_CONNECTED;
}

/** Players (the snapshot Perception and WorldModel read); team_filter 1/2, else all. */
static int Sota_EntityQuery(sota_entity_t *out, int max_out, int team_filter)
{
	int i, n = 0;

	for (i = 0; i < level.maxclients; i++)
	{
		gentity_t *ent;
		gclient_t *cl;
		int       team;

		if (!Sota_ClientValid(i))
		{
			continue;
		}
		ent  = &g_entities[i];
		cl   = ent->client;
		team = Sota_TeamToAbi(cl->sess.sessionTeam);
		if ((team_filter == 1 || team_filter == 2) && team != team_filter)
		{
			continue;
		}
		if (out && n < max_out)
		{
			sota_entity_t *e = &out[n];

			e->num        = i;
			e->team       = team;
			e->cls        = team ? cl->sess.playerType : -1;
			e->origin     = Sota_VecOut(cl->ps.origin);
			e->health     = cl->ps.stats[STAT_HEALTH];
			e->life_state = Sota_LifeState(ent);
			e->weapon     = Sota_HeldWeapon(ent);
			e->max_health = cl->ps.stats[STAT_MAX_HEALTH];
			e->view_yaw   = cl->ps.viewangles[YAW];
		}
		n++;
	}
	return n;
}

static const char *Sota_CvarGet(const char *name)
{
	static char buf[4][MAX_CVAR_VALUE_STRING];
	static int  next;
	char        *b = buf[next++ & 3];

	trap_Cvar_VariableStringBuffer(name, b, MAX_CVAR_VALUE_STRING);
	return b;
}

static void Sota_CvarSet(const char *name, const char *value)
{
	trap_Cvar_Set(name, value);
}

static qboolean Sota_IsSotabot(int clientNum)
{
	char userinfo[MAX_INFO_STRING];

	trap_GetUserinfo(clientNum, userinfo, sizeof(userinfo));
	return !Q_strncmp(Info_ValueForKey(userinfo, "cl_guid"), SOTA_GUID_PREFIX, (int)strlen(SOTA_GUID_PREFIX)) ? qtrue : qfalse;
}

/**
 * The first weapons of a class's loadout for the team: the library picks
 * loadouts through the limbo command afterwards (FR-B23).
 */
static void Sota_DefaultLoadout(gentity_t *bot, int team, int cls)
{
	bg_playerclass_t *ci = BG_GetPlayerClassInfo(team, cls);

	if (!ci)
	{
		return;
	}
	bot->client->sess.latchPlayerType    = cls;
	bot->client->sess.playerType         = cls;
	bot->client->sess.latchPlayerWeapon  = ci->classPrimaryWeapons[0].weapon;
	bot->client->sess.latchPlayerWeapon2 = ci->classSecondaryWeapons[0].weapon;
}

/** Allocates a client, connects it with the slot's SOTABOT<NN> guid and joins team and class. */
static int Sota_AddBot(int team, int cls, const char *name)
{
	char      userinfo[MAX_INFO_STRING] = { 0 };
	char      guid[33];
	const char *reason;
	gentity_t *bot;
	int       num;

	// G79: spawn points register on the level's first frame, after the library's
	// first update; a client spawning before then stops the game ("No spawnpoints found")
	if (!level.numSpawnPoints)
	{
		return -1;
	}
	num = trap_BotAllocateClient(-1);
	if (num < 0)
	{
		G_Printf(S_COLOR_YELLOW "sotabot: no free client slot\n");
		return -1;
	}
	Com_sprintf(guid, sizeof(guid), SOTA_GUID_PREFIX "%02d", num);
	Info_SetValueForKey(userinfo, "name", (name && *name) ? name : va("SotaBot%02d", num));
	Info_SetValueForKey(userinfo, "rate", "25000");
	Info_SetValueForKey(userinfo, "snaps", "20");
	Info_SetValueForKey(userinfo, "ip", "localhost");
	Info_SetValueForKey(userinfo, "cl_guid", guid);
	trap_SetUserinfo(num, userinfo);

	reason = ClientConnect(num, qtrue, qtrue);
	bot    = &g_entities[num];
	if (reason || !bot->inuse)
	{
		G_Printf(S_COLOR_YELLOW "sotabot: could not connect bot: %s\n", reason ? reason : "unknown");
		trap_DropClient(num, "disconnected", 0);
		return -1;
	}
	s_bot[num]         = qtrue;
	s_prevButtons[num] = 0;

	if (team == 1 || team == 2)
	{
		team_t gteam = (team == 1) ? TEAM_AXIS : TEAM_ALLIES;

		if (cls >= PC_SOLDIER && cls <= PC_COVERTOPS)
		{
			Sota_DefaultLoadout(bot, gteam, cls);
		}
		SetTeam(bot, (team == 1) ? "axis" : "allies", qtrue, bot->client->sess.latchPlayerWeapon, bot->client->sess.latchPlayerWeapon2, qtrue);
	}
	return num;
}

static void Sota_RemoveBot(int bot)
{
	if (bot >= 0 && bot < MAX_CLIENTS && s_bot[bot] && g_entities[bot].inuse)
	{
		trap_DropClient(bot, "disconnected", 0);
	}
}

/**
 * Builds the bot's usercmd as a human client's arrives (integration.md §5):
 * the facing as cmd.angles relative to delta_angles (the server's spread
 * and recoil apply), the move as forward/right/up, every button a level.
 * Alternate fire is a weapon switch in ET (the weapalt key): its press
 * selects the held weapon's alternate. Prone is a toggle: pressed while the
 * stance and SOTA_BUTTON_PRONE disagree.
 */
static void Sota_SetBotInput(int botNum, const sota_bot_input_t *in)
{
	usercmd_t     cmd;
	gentity_t     *bot;
	playerState_t *ps;
	unsigned int  b, pressed;
	int           i, weapon;

	if (botNum < 0 || botNum >= MAX_CLIENTS || !s_bot[botNum] || !in || !Sota_ClientValid(botNum))
	{
		return;
	}
	bot     = &g_entities[botNum];
	ps      = &bot->client->ps;
	b       = in->buttons & SOTA_BUTTON_MASK_ALL;
	pressed = b & ~s_prevButtons[botNum];
	s_prevButtons[botNum] = b;

	Com_Memset(&cmd, 0, sizeof(cmd));
	cmd.identClient = botNum;
	cmd.serverTime  = level.time;

	// weapon: keep the held one while reloading or when the library names none
	weapon = (in->weapon == SOTA_WEAPON_NONE) ? WP_NONE : Sota_WeaponFromAbi(bot, in->weapon);
	if (weapon == WP_NONE || ps->weaponstate == WEAPON_RELOADING || ps->weaponstate == WEAPON_DROPPING_TORELOAD || ps->weaponstate == WEAPON_RAISING_TORELOAD)
	{
		weapon = ps->weapon;
	}
	if ((pressed & SOTA_BUTTON_ALT_FIRE) && GetWeaponTableData(ps->weapon)->weapAlts && weapon == ps->weapon)
	{
		weapon = GetWeaponTableData(ps->weapon)->weapAlts;
	}
	cmd.weapon = (byte)weapon;

	if (b & SOTA_BUTTON_FIRE)
	{
		cmd.buttons |= BUTTON_ATTACK;
	}
	if (b & SOTA_BUTTON_SPRINT)
	{
		cmd.buttons |= BUTTON_SPRINT;
	}
	if (b & SOTA_BUTTON_USE)
	{
		cmd.buttons |= BUTTON_ACTIVATE;
	}
	if (b & SOTA_BUTTON_RELOAD)
	{
		cmd.wbuttons |= WBUTTON_RELOAD;
	}
	if (b & SOTA_BUTTON_ZOOM)
	{
		cmd.wbuttons |= WBUTTON_ZOOM;
	}
	if (b & SOTA_BUTTON_LEAN_LEFT)
	{
		cmd.wbuttons |= WBUTTON_LEANLEFT;
	}
	else if (b & SOTA_BUTTON_LEAN_RIGHT)
	{
		cmd.wbuttons |= WBUTTON_LEANRIGHT;
	}
	if (((b & SOTA_BUTTON_PRONE) != 0) != ((ps->eFlags & EF_PRONE) != 0))
	{
		cmd.wbuttons |= WBUTTON_PRONE;
	}

	if (ps->pm_type >= PM_DEAD || (ps->pm_flags & (PMF_LIMBO | PMF_TIME_LOCKPLAYER)))
	{
		cmd.buttons  &= ~BUTTON_ATTACK;
		cmd.wbuttons &= ~WBUTTON_PRONE;
		// G97: a downed player taps out to limbo with upmove > 0 (ClientThink_real)
		if (ps->pm_type == PM_DEAD && (b & SOTA_BUTTON_JUMP))
		{
			cmd.upmove = 127;
		}
	}
	else
	{
		vec3_t facing, flat, forward, right, move;
		float  len;

		Sota_VecIn(in->facing, facing);
		for (i = 0; i < 3; i++)
		{
			cmd.angles[i] = ANGLE2SHORT(facing[i]) - ps->delta_angles[i];
		}

		VectorSet(flat, 0, facing[YAW], 0);
		AngleVectors(flat, forward, right, NULL);
		Sota_VecIn(in->move, move);
		move[2] = 0;
		len     = VectorLength(move);
		if (len > 1.0f)
		{
			VectorScale(move, 1.0f / len, move);
		}
		cmd.forwardmove = (signed char)(DotProduct(forward, move) * 127.0f);
		cmd.rightmove   = (signed char)(DotProduct(right, move) * 127.0f);
		if (b & SOTA_BUTTON_JUMP)
		{
			cmd.upmove = 127;
		}
		else if (b & SOTA_BUTTON_CROUCH)
		{
			cmd.upmove = -127;
		}
	}
	trap_BotUserCommand(botNum, &cmd);
}

/** The class's weapon for the team that maps to the ABI id, from the given loadout row; 0 if none. */
static int Sota_ClassWeapon(const bg_weaponclass_t *row, int id)
{
	int i;

	for (i = 0; i < MAX_WEAPS_PER_CLASS && row[i].weapon; i++)
	{
		if (Sota_WeaponToAbi(row[i].weapon) == id)
		{
			return row[i].weapon;
		}
	}
	return 0;
}

/**
 * The limbo choice (ABI v8, G73), latched as the limbo panel does: its own
 * team command with game weapon numbers (the class's weapons for the team
 * that map to the ids; 0 lets the game pick the class default) and, for a
 * spawn inventory entry, setspawnpt with the entry's spawn-target index.
 */
static void Sota_SetLoadout(int botNum, int team, int cls, int primary, int secondary, int spawn)
{
	char             cmd[MAX_STRING_CHARS];
	bg_playerclass_t *ci;
	gentity_t        *sp;
	team_t           gteam;

	if (botNum < 0 || botNum >= MAX_CLIENTS || !s_bot[botNum] || !Sota_ClientValid(botNum) || (team != 1 && team != 2) || cls < PC_SOLDIER || cls > PC_COVERTOPS)
	{
		return;
	}
	gteam = (team == 1) ? TEAM_AXIS : TEAM_ALLIES;
	ci    = BG_GetPlayerClassInfo(gteam, cls);
	if (!ci)
	{
		return;
	}
	Com_sprintf(cmd, sizeof(cmd), "team %s %d %d %d", (gteam == TEAM_AXIS) ? "r" : "b", cls,
	            Sota_ClassWeapon(ci->classPrimaryWeapons, primary), Sota_ClassWeapon(ci->classSecondaryWeapons, secondary));
	trap_EA_Command(botNum, cmd);

	if (spawn >= MAX_CLIENTS && spawn < level.num_entities)
	{
		sp = &g_entities[spawn];
		if (sp->inuse && sp->s.eType == ET_WOLF_OBJECTIVE)
		{
			Com_sprintf(cmd, sizeof(cmd), "setspawnpt %d", sp->count - CS_MULTI_SPAWNTARGETS + 1);
			trap_EA_Command(botNum, cmd);
		}
	}
}

static void Sota_BotCommand(int bot, const char *text)
{
	char buf[MAX_STRING_CHARS];

	if (bot < 0 || bot >= MAX_CLIENTS || !s_bot[bot] || !text || !Sota_ClientValid(bot))
	{
		return;
	}
	Q_strncpyz(buf, text, sizeof(buf));
	trap_EA_Command(bot, buf);
}

static int Sota_GametypeToAbi(int gt)
{
	switch (gt)
	{
	case GT_WOLF:           return SOTA_GAMETYPE_OBJECTIVE;
	case GT_WOLF_STOPWATCH: return SOTA_GAMETYPE_STOPWATCH;
	case GT_WOLF_CAMPAIGN:  return SOTA_GAMETYPE_CAMPAIGN;
	case GT_WOLF_LMS:       return SOTA_GAMETYPE_LMS;
	case GT_WOLF_MAPVOTE:   return SOTA_GAMETYPE_MAPVOTE;
	default:                return SOTA_GAMETYPE_OTHER;
	}
}

static int Sota_GamestateToAbi(int gs)
{
	switch (gs)
	{
	case GS_PLAYING:         return SOTA_GAMESTATE_PLAYING;
	case GS_WARMUP_COUNTDOWN: return SOTA_GAMESTATE_WARMUP_COUNTDOWN;
	case GS_INTERMISSION:    return SOTA_GAMESTATE_INTERMISSION;
	default:                 return SOTA_GAMESTATE_WARMUP;
	}
}

/** Time to the team's next reinforcement, as the limbo clock shows it. */
static int Sota_NextWave(int offset, int interval)
{
	if (interval <= 0)
	{
		return 0;
	}
	return interval - ((offset + level.timeCurrent - level.startTime) % interval);
}

static int Sota_RoundInfo(sota_round_info_t *out)
{
	char cs[MAX_STRING_CHARS];
	const char *d;

	if (!out)
	{
		return -1;
	}
	Com_Memset(out, 0, sizeof(*out));
	out->gametype   = Sota_GametypeToAbi(g_gametype.integer);
	out->game_state = Sota_GamestateToAbi(g_gamestate.integer);

	// wm_set_defending_team: 0 Axis, 1 Allies
	trap_GetConfigstring(CS_MULTI_INFO, cs, sizeof(cs));
	d                   = Info_ValueForKey(cs, "d");
	out->defending_team = *d ? Q_atoi(d) + 1 : 0;

	out->time_remaining_ms = (g_timelimit.value > 0) ? MAX(0, (int)(g_timelimit.value * 60000.f) - (level.timeCurrent - level.startTime)) : -1;
	out->wave_interval_ms[0] = g_redlimbotime.integer;
	out->wave_interval_ms[1] = g_bluelimbotime.integer;
	out->next_wave_ms[0]     = Sota_NextWave(level.dwRedReinfOffset, g_redlimbotime.integer);
	out->next_wave_ms[1]     = Sota_NextWave(level.dwBlueReinfOffset, g_bluelimbotime.integer);
	if (g_gametype.integer == GT_WOLF_STOPWATCH)
	{
		out->stopwatch_round = g_currentRound.integer + 1;
		out->time_to_beat_ms = (g_currentRound.integer == 1) ? (int)(g_nextTimeLimit.value * 60000.f) : -1;
	}
	else
	{
		out->time_to_beat_ms = -1;
	}
	out->max_lives[0] = g_axismaxlives.integer > 0 ? g_axismaxlives.integer : g_maxlives.integer;
	out->max_lives[1] = g_alliedmaxlives.integer > 0 ? g_alliedmaxlives.integer : g_maxlives.integer;

	// the HUD landmine counter, as the game manager publishes it
	if (level.gameManager)
	{
		out->landmines_left[0] = level.gameManager->s.otherEntityNum;
		out->landmines_left[1] = level.gameManager->s.otherEntityNum2;
	}
	else
	{
		out->landmines_left[0] = out->landmines_left[1] = team_maxLandmines.integer;
	}
	out->sudden_death  = level.suddenDeath ? true : false;
	out->friendly_fire = g_friendlyFire.integer ? true : false;
	return 0;
}

// --- Objective inventory ---------------------------------------------------

/*
 * One entry per objective the game exposes (overview.md §5.6):
 *  - an objective trigger (trigger_objective_info) targeting a
 *    func_constructible: CONSTRUCTIBLE (COMMAND_POST with IS_COMMANDPOST),
 *    owner and build team the team that builds it (0 for a command post both
 *    teams build), status BUILT or INTACT (not built);
 *  - one targeting a func_explosive: DESTRUCTIBLE, owned by the team the
 *    trigger names; the game frees the trigger when the target falls, so the
 *    glue remembers it and reports it DESTROYED;
 *  - the home entity of a carried objective (team_CTF_red/blueflag, red is
 *    Axis): CARRY, with its carrier while carried, DROPPED with the dropped
 *    copy's position, else INTACT at home;
 *  - a delivery volume (trigger_flagonly): DELIVERY, owned by the team whose
 *    carriers use it (the other team of the flag it accepts);
 *  - a capturable flag (team_WOLF_checkpoint): CHECKPOINT, owner its holder,
 *    build team the team allowed to raise it (0 both);
 *  - a spawn region (team_WOLF_objective): SPAWN, INACTIVE while disabled;
 *  - a damageable script mover: VEHICLE, build team its escort team,
 *    IMMOBILIZED at 0 health;
 *  - an emplaced gun: MG_NEST, DESTROYED while repairable;
 *  - a health or ammo cabinet's volume: CABINET_HEALTH / CABINET_AMMO.
 * Inventory entries are keyed by entity number: the touched trigger, a
 * charge's bound objective and the inventory agree on it. ABI v8: an entry
 * an armed stick of dynamite binds to is armed, by the stick's team.
 */

#define SOTA_MAX_REMEMBERED 32
#define SOTA_MAX_ARMED      32

static void Sota_DynamiteBinding(gentity_t *stick, team_t team, int *bound, qboolean *blocked);

typedef struct
{
	qboolean used;
	sota_objective_t obj;
} sotaRemembered_t;

static sotaRemembered_t s_remembered[SOTA_MAX_REMEMBERED];

static void Sota_SetName(sota_objective_t *o, const char *name, const char *fallback)
{
	Q_strncpyz(o->name, (name && *name) ? name : fallback, sizeof(o->name));
}

static int Sota_DestroyClass(gentity_t *target)
{
	if (target->spawnflags & CONSTRUCTIBLE_INVULNERABLE && !Q_stricmp(target->classname, "func_constructible"))
	{
		return SOTA_DESTROY_NONE;
	}
	switch (target->constructibleStats.weaponclass)
	{
	case 1:  return SOTA_DESTROY_SATCHEL;
	case 2:  return SOTA_DESTROY_DYNAMITE;
	default: return SOTA_DESTROY_ANY;
	}
}

static int Sota_ConstructibleTeam(gentity_t *c)
{
	if (c->spawnflags & AXIS_CONSTRUCTIBLE)
	{
		return 1;
	}
	if (c->spawnflags & ALLIED_CONSTRUCTIBLE)
	{
		return 2;
	}
	return 0;
}

static void Sota_Center(gentity_t *ent, vec3_t out)
{
	if (ent->r.bmodel || !VectorCompare(ent->r.absmin, ent->r.absmax))
	{
		VectorAdd(ent->r.absmin, ent->r.absmax, out);
		VectorScale(out, 0.5f, out);
	}
	else
	{
		VectorCopy(ent->r.currentOrigin, out);
	}
}

/** Fills o for an objective trigger; false when it names no constructible or explosive. */
static qboolean Sota_ObjectiveTrigger(gentity_t *toi, sota_objective_t *o)
{
	gentity_t *t = toi->target_ent;
	vec3_t    c;

	// The trigger links its target on the fourth frame
	// (Think_SetupObjectiveInfo); the library reads the inventory at map
	// load, before it — resolve the target the same way meanwhile.
	if (!t && toi->target && toi->target[0])
	{
		t = G_FindByTargetname(&g_entities[MAX_CLIENTS - 1], toi->target);
	}

	if (!t || !t->classname)
	{
		return qfalse;
	}
	Sota_Center(toi, c);
	o->origin = Sota_VecOut(c);
	Sota_SetName(o, toi->track, toi->scriptName);
	o->stages = 1;

	if (!Q_stricmp(t->classname, "func_constructible"))
	{
		gentity_t *other = toi->chain;
		int       team   = Sota_ConstructibleTeam(t);
		qboolean  built  = G_ConstructionIsFullyBuilt(t);

		o->kind            = (toi->spawnflags & 64) ? SOTA_OBJ_COMMAND_POST : SOTA_OBJ_CONSTRUCTIBLE;
		o->destroy_class   = Sota_DestroyClass(t);
		o->build_cost_bars = t->constructibleStats.chargebarreq;
		o->build_time_ms   = t->constructibleStats.duration;
		o->stages          = t->count2 > 0 ? t->count2 : 1;
		if (other && other != t && !Q_stricmp(other->classname, "func_constructible"))
		{
			// a site each team builds its own (command posts)
			if (G_ConstructionIsFullyBuilt(other))
			{
				team  = Sota_ConstructibleTeam(other);
				built = qtrue;
			}
			else if (!built)
			{
				team = 0;
			}
			o->build_team = 0;
		}
		else
		{
			o->build_team = team;
		}
		o->owner_team = built ? team : (o->build_team ? o->build_team : 0);
		o->status     = built ? SOTA_OBJSTATUS_BUILT : SOTA_OBJSTATUS_INTACT;
	}
	else if (!Q_stricmp(t->classname, "func_explosive"))
	{
		o->kind          = SOTA_OBJ_DESTRUCTIBLE;
		o->owner_team    = (toi->spawnflags & AXIS_OBJECTIVE) ? 1 : (toi->spawnflags & ALLIED_OBJECTIVE) ? 2 : 0;
		o->destroy_class = Sota_DestroyClass(t);
		o->status        = SOTA_OBJSTATUS_INTACT;
	}
	else
	{
		return qfalse;
	}
	if (toi->spawnflags & 128)
	{
		o->status = SOTA_OBJSTATUS_INACTIVE;
	}
	return qtrue;
}

static void Sota_Remember(const sota_objective_t *o)
{
	int i, free_slot = -1;

	for (i = 0; i < SOTA_MAX_REMEMBERED; i++)
	{
		if (s_remembered[i].used && s_remembered[i].obj.entity_num == o->entity_num)
		{
			s_remembered[i].obj = *o;
			return;
		}
		if (!s_remembered[i].used && free_slot < 0)
		{
			free_slot = i;
		}
	}
	if (free_slot >= 0)
	{
		s_remembered[free_slot].used = qtrue;
		s_remembered[free_slot].obj  = *o;
	}
}

/* ABI v13 (G119): the most items each flag has given out at once (its
 * map count, the first s.density), by entity number. */
static int s_carry_total[MAX_GENTITIES];

static void Sota_Carry(gentity_t *flag, sota_objective_t *o)
{
	int       i, total;
	int       pw = !Q_stricmp(flag->classname, "team_CTF_redflag") ? PW_REDFLAG : PW_BLUEFLAG;
	gentity_t *e;
	int       dropped = -1;

	o->kind        = SOTA_OBJ_CARRY;
	o->owner_team  = (pw == PW_REDFLAG) ? 1 : 2;
	o->origin      = Sota_VecOut(flag->s.origin);
	o->home_origin = o->origin;
	o->at_home     = flag->s.density > 0 ? flag->s.density : 0;
	o->out_n       = 0;
	Sota_SetName(o, flag->message, flag->scriptName);

	for (i = 0; i < level.maxclients && o->out_n < SOTA_MAX_CARRY_OUT; i++)
	{
		if (!Sota_ClientValid(i))
		{
			continue;
		}
		e = &g_entities[i];
		if (e->client->ps.powerups[pw] && e->client->flagParent == flag->s.number)
		{
			o->out[o->out_n].carrier_num = i;
			o->out[o->out_n].origin      = Sota_VecOut(e->client->ps.origin);
			o->out_n++;
		}
	}
	for (i = MAX_CLIENTS; i < level.num_entities && o->out_n < SOTA_MAX_CARRY_OUT; i++)
	{
		e = &g_entities[i];
		if (e->inuse && (e->flags & FL_DROPPED_ITEM) && e->item && e->item->giType == IT_TEAM && e->s.otherEntityNum == flag->s.number)
		{
			if (dropped < 0)
			{
				dropped = o->out_n;
			}
			o->out[o->out_n].carrier_num = -1;
			o->out[o->out_n].origin      = Sota_VecOut(e->r.currentOrigin);
			o->out_n++;
		}
	}

	total = o->at_home + o->out_n;
	if (total > s_carry_total[flag->s.number])
	{
		s_carry_total[flag->s.number] = total;
	}
	o->stages = s_carry_total[flag->s.number] > 0 ? s_carry_total[flag->s.number] : 1;

	if (o->out_n > 0 && o->out[0].carrier_num >= 0)
	{
		o->status      = SOTA_OBJSTATUS_CARRIED;
		o->carrier_num = o->out[0].carrier_num;
		o->origin      = o->out[0].origin;
	}
	else if (dropped >= 0)
	{
		o->status = SOTA_OBJSTATUS_DROPPED;
		o->origin = o->out[dropped].origin;
	}
	else
	{
		o->status = o->at_home > 0 ? SOTA_OBJSTATUS_INTACT : SOTA_OBJSTATUS_SECURED;
	}
}

/** Fills o from entity ent; false when ent is not an objective. */
static qboolean Sota_InventoryEntry(gentity_t *ent, sota_objective_t *o)
{
	vec3_t c;

	Com_Memset(o, 0, sizeof(*o));
	o->entity_num  = ent->s.number;
	o->carrier_num = -1;
	o->stages      = 1;

	switch (ent->s.eType)
	{
	case ET_OID_TRIGGER:
		return Sota_ObjectiveTrigger(ent, o);
	case ET_TRIGGER_FLAGONLY:
	case ET_TRIGGER_FLAGONLY_MULTIPLE:
		o->kind       = SOTA_OBJ_DELIVERY;
		o->owner_team = (ent->spawnflags & 1) ? 2 : (ent->spawnflags & 2) ? 1 : 0; // RED_FLAG: Allies deliver it
		o->status     = SOTA_OBJSTATUS_INTACT;
		Sota_Center(ent, c);
		o->origin = Sota_VecOut(c);
		Sota_SetName(o, ent->scriptName, "delivery");
		return qtrue;
	case ET_WOLF_OBJECTIVE:
		o->kind       = SOTA_OBJ_SPAWN;
		o->owner_team = Sota_TeamToAbi((team_t)(ent->count2 & ~256));
		o->status     = (ent->count2 & 256) ? SOTA_OBJSTATUS_INACTIVE : SOTA_OBJSTATUS_INTACT;
		o->origin     = Sota_VecOut(ent->s.origin);
		Sota_SetName(o, ent->message, "spawn");
		return qtrue;
	case ET_MG42_BARREL:
		o->kind   = SOTA_OBJ_MG_NEST;
		o->status = (ent->s.frame != 0 || ent->health <= 0) ? SOTA_OBJSTATUS_DESTROYED : SOTA_OBJSTATUS_INTACT;
		o->origin = Sota_VecOut(ent->r.currentOrigin);
		Sota_SetName(o, va("mg42_%d", ent->s.number), "mg42");
		return qtrue;
	case ET_HEALER:
	case ET_SUPPLIER:
		o->kind   = (ent->s.eType == ET_HEALER) ? SOTA_OBJ_CABINET_HEALTH : SOTA_OBJ_CABINET_AMMO;
		o->status = SOTA_OBJSTATUS_INTACT;
		Sota_Center(ent, c);
		o->origin = Sota_VecOut(c);
		Sota_SetName(o, va("%s_%d", (ent->s.eType == ET_HEALER) ? "health" : "ammo", ent->s.number), "cabinet");
		return qtrue;
	case ET_MOVER:
		if (!ent->classname || Q_stricmp(ent->classname, "script_mover") || !ent->count || !(ent->spawnflags & (32 | 64)))
		{
			return qfalse; // only damageable team movers (tanks, trucks)
		}
		o->kind       = SOTA_OBJ_VEHICLE;
		o->build_team = (ent->spawnflags & 32) ? 2 : 1;
		o->owner_team = o->build_team;
		o->status     = (ent->health <= 0) ? SOTA_OBJSTATUS_IMMOBILIZED : SOTA_OBJSTATUS_INTACT;
		o->origin     = Sota_VecOut(ent->r.currentOrigin);
		Sota_SetName(o, ent->scriptName, "vehicle");
		return qtrue;
	case ET_ITEM:
		if (ent->item && ent->item->giType == IT_TEAM && !(ent->flags & FL_DROPPED_ITEM))
		{
			Sota_Carry(ent, o);
			return qtrue;
		}
		return qfalse;
	default:
		if (ent->classname && !Q_stricmp(ent->classname, "team_WOLF_checkpoint"))
		{
			o->kind       = SOTA_OBJ_CHECKPOINT;
			o->owner_team = Sota_TeamToAbi((team_t)ent->count);
			o->build_team = (ent->spawnflags & 4) ? 1 : (ent->spawnflags & 8) ? 2 : 0;
			o->status     = SOTA_OBJSTATUS_INTACT;
			o->origin     = Sota_VecOut(ent->r.currentOrigin);
			Sota_SetName(o, ent->scriptName, "checkpoint");
			return qtrue;
		}
		return qfalse;
	}
}

/**
 * ABI v8 (G74): the objectives armed dynamite binds to, and the arming team
 * (the "dynamite planted" popup every player sees).
 */
static int Sota_ArmedCharges(int *objective, int *team, int max)
{
	int i, n = 0;

	for (i = MAX_CLIENTS; i < level.num_entities && n < max; i++)
	{
		gentity_t *e = &g_entities[i];
		int       bound;
		qboolean  blocked;

		if (!e->inuse || e->s.eType != ET_MISSILE || e->s.weapon != WP_DYNAMITE || e->think != G_ExplodeMissile)
		{
			continue;
		}
		if (e->s.teamNum != TEAM_AXIS && e->s.teamNum != TEAM_ALLIES)
		{
			continue;
		}
		Sota_DynamiteBinding(e, (team_t)e->s.teamNum, &bound, &blocked);
		if (bound >= 0)
		{
			objective[n] = bound;
			team[n]      = Sota_TeamToAbi((team_t)e->s.teamNum);
			n++;
		}
	}
	return n;
}

static void Sota_MarkArmed(sota_objective_t *o, const int *objective, const int *team, int n)
{
	int k;

	for (k = 0; k < n; k++)
	{
		if (objective[k] == o->entity_num)
		{
			o->armed    = true;
			o->armed_by = team[k];
			return;
		}
	}
}

static int Sota_ObjectiveInventory(sota_objective_t *out, int max_out)
{
	int              i, n = 0, n_armed;
	sota_objective_t o;
	qboolean         live[SOTA_MAX_REMEMBERED];
	int              armedObj[SOTA_MAX_ARMED], armedTeam[SOTA_MAX_ARMED];

	Com_Memset(live, 0, sizeof(live));
	n_armed = out ? Sota_ArmedCharges(armedObj, armedTeam, SOTA_MAX_ARMED) : 0;
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *ent = &g_entities[i];
		int       r;

		if (!ent->inuse || !Sota_InventoryEntry(ent, &o))
		{
			continue;
		}
		if (o.kind == SOTA_OBJ_DESTRUCTIBLE)
		{
			Sota_Remember(&o);
		}
		for (r = 0; r < SOTA_MAX_REMEMBERED; r++)
		{
			if (s_remembered[r].used && s_remembered[r].obj.entity_num == o.entity_num)
			{
				live[r] = qtrue;
			}
		}
		if (out && n < max_out)
		{
			Sota_MarkArmed(&o, armedObj, armedTeam, n_armed);
			out[n] = o;
		}
		n++;
	}
	// a destructible's trigger is freed when it falls: report it destroyed
	for (i = 0; i < SOTA_MAX_REMEMBERED; i++)
	{
		if (!s_remembered[i].used || live[i])
		{
			continue;
		}
		s_remembered[i].obj.status = SOTA_OBJSTATUS_DESTROYED;
		if (out && n < max_out)
		{
			out[n] = s_remembered[i].obj;
		}
		n++;
	}
	return n;
}

// --- Self-state --------------------------------------------------------------

static int Sota_HintToAbi(int hint)
{
	switch (hint)
	{
	case HINT_REVIVE:               return SOTA_HINT_REVIVE;
	case HINT_BUILD:
	case HINT_CONSTRUCTIBLE:
	case HINT_TANK:                 return SOTA_HINT_CONSTRUCT;
	case HINT_DISARM:
	case HINT_DYNAMITE:
	case HINT_SATCHELCHARGE:        return SOTA_HINT_DISARM;
	case HINT_BREAKABLE:            return SOTA_HINT_BREAKABLE;
	case HINT_BREAKABLE_DYNAMITE:   return SOTA_HINT_BREAKABLE_DYNAMITE;
	case HINT_UNIFORM:              return SOTA_HINT_UNIFORM;
	case HINT_MG42:                 return SOTA_HINT_MOUNT;
	case HINT_HEALTH:               return SOTA_HINT_PICKUP_HEALTH;
	case HINT_AMMO:                 return SOTA_HINT_PICKUP_AMMO;
	case HINT_WEAPON:               return SOTA_HINT_PICKUP_WEAPON;
	case HINT_POWERUP:              return SOTA_HINT_PICKUP_OBJECTIVE; // an enemy carry objective
	case HINT_DOOR:
	case HINT_DOOR_ROTATING:        return SOTA_HINT_DOOR;
	case HINT_DOOR_LOCKED:
	case HINT_DOOR_ROTATING_LOCKED: return SOTA_HINT_DOOR_LOCKED; // ABI v12 (G89)
	case HINT_BUTTON:               return SOTA_HINT_BUTTON;
	case HINT_ACTIVATE:             return SOTA_HINT_ACTIVATE;
	case HINT_RESTRICTED:           return SOTA_HINT_PICKUP_RESTRICTED;
	case HINT_LANDMINE:             return SOTA_HINT_MINE_SPOTTING;
	case HINT_NO_DARM_FIRST_REVIVE: return SOTA_HINT_DISARM_BLOCKED;
	default:                        return SOTA_HINT_NONE;
	}
}

/** G_IsWeaponDisabled without its limbo centre-print (the limbo panel's greying). */
static qboolean Sota_WeaponDisabled(gentity_t *ent, weapon_t weapon)
{
	weaponTable_t *wt = GetWeaponTableData(weapon);
	int           playerCount, weaponCount, maxCount = -1;
	const char    *weaponString = "";

	if (!(wt->skillBased == SK_HEAVY_WEAPONS || (wt->type & WEAPON_TYPE_RIFLENADE)
	      || (GetWeaponTableData(wt->weapAlts)->type & WEAPON_TYPE_RIFLENADE)))
	{
		return qfalse;
	}
	playerCount = G_TeamCount(ent, -1);
	weaponCount = G_TeamCount(ent, weapon);
	if (wt->skillBased == SK_HEAVY_WEAPONS && weaponCount >= ceil(playerCount * g_heavyWeaponRestriction.integer * 0.01))
	{
		return qtrue;
	}
	if (wt->type & WEAPON_TYPE_PANZER)
	{
		maxCount     = team_maxRockets.integer;
		weaponString = team_maxRockets.string;
	}
	else if (wt->type & WEAPON_TYPE_MG)
	{
		maxCount     = team_maxMachineguns.integer;
		weaponString = team_maxMachineguns.string;
	}
	else if (wt->type & WEAPON_TYPE_MORTAR)
	{
		maxCount     = team_maxMortars.integer;
		weaponString = team_maxMortars.string;
	}
	else if ((wt->type & WEAPON_TYPE_RIFLENADE) || (GetWeaponTableData(wt->weapAlts)->type & WEAPON_TYPE_RIFLENADE))
	{
		maxCount     = team_maxRiflegrenades.integer;
		weaponString = team_maxRiflegrenades.string;
	}
	else if (weapon == WP_FLAMETHROWER)
	{
		maxCount     = team_maxFlamers.integer;
		weaponString = team_maxFlamers.string;
	}
	if (maxCount == -1)
	{
		return qfalse;
	}
	if (strstr(weaponString, "%-"))
	{
		maxCount = floor(maxCount * playerCount * 0.01);
	}
	else if (strstr(weaponString, "%"))
	{
		maxCount = ceil(maxCount * playerCount * 0.01);
	}
	if (wt->weapAlts)
	{
		weaponCount += G_TeamCount(ent, wt->weapAlts);
	}
	return weaponCount >= maxCount;
}

static float Sota_ChargeTime(gentity_t *ent)
{
	int t = ent->client->sess.sessionTeam - TEAM_AXIS;

	if (t < 0 || t > 1)
	{
		return 0;
	}
	switch (ent->client->sess.playerType)
	{
	case PC_SOLDIER:   return level.soldierChargeTime[t];
	case PC_MEDIC:     return level.medicChargeTime[t];
	case PC_ENGINEER:  return level.engineerChargeTime[t];
	case PC_FIELDOPS:  return level.fieldopsChargeTime[t];
	case PC_COVERTOPS: return level.covertopsChargeTime[t];
	default:           return 0;
	}
}

static int Sota_FullLoad(gentity_t *ent, int w)
{
	weaponTable_t *wt = GetWeaponTableData(w);
	int           load;

	if (w <= WP_NONE || w >= WP_NUM_WEAPONS)
	{
		return 0;
	}
	load = BG_MaxAmmoForWeapon((weapon_t)w, ent->client->sess.skill, ent->client->sess.playerType);
	if (wt->useClip)
	{
		load += wt->maxClip;
	}
	return load;
}

static int Sota_BotSelfState(int botNum, sota_self_state_t *out)
{
	gentity_t     *ent;
	playerState_t *ps;
	float         charge;
	int           w, n = 0, grenade;

	if (!out || botNum < 0 || botNum >= MAX_CLIENTS || !s_bot[botNum] || !Sota_ClientValid(botNum))
	{
		return -1;
	}
	ent = &g_entities[botNum];
	ps  = &ent->client->ps;
	Com_Memset(out, 0, sizeof(*out));

	// Round 29 (G92): ClientThink skips the cursor-hint check for SVF_BOT
	// clients; run the engine's own check here, at most once a frame, as it
	// does for a human (same throttle field).
	if (ent->lastHintCheckTime < level.time)
	{
		G_CheckForCursorHints(ent);
		ent->lastHintCheckTime = level.time + FRAMETIME;
	}

	out->health     = ps->stats[STAT_HEALTH];
	out->max_health = ps->stats[STAT_MAX_HEALTH];
	charge          = Sota_ChargeTime(ent);
	out->power_charge = (charge > 0) ? Com_Clamp(0.f, 1.f, (level.time - ps->classWeaponTime) / charge) : 1.f;
	out->weapon       = Sota_HeldWeapon(ent);
	if (ps->weapon > WP_NONE && ps->weapon < WP_NUM_WEAPONS)
	{
		out->ammo_clip    = ps->ammoclip[GetWeaponTableData(ps->weapon)->clipIndex];
		out->ammo_reserve = ps->ammo[GetWeaponTableData(ps->weapon)->ammoIndex];
	}
	grenade       = (ent->client->sess.sessionTeam == TEAM_AXIS) ? WP_GRENADE_LAUNCHER : WP_GRENADE_PINEAPPLE;
	out->grenades = COM_BitCheck(ps->weapons, grenade) ? ps->ammoclip[GetWeaponTableData(grenade)->clipIndex] : 0;
	out->syringes = COM_BitCheck(ps->weapons, WP_MEDIC_SYRINGE) ? ps->ammoclip[GetWeaponTableData(WP_MEDIC_SYRINGE)->clipIndex] : 0;

	out->cursor_hint        = Sota_HintToAbi(ps->serverCursorHint);
	out->cursor_hint_val    = out->cursor_hint != SOTA_HINT_NONE ? ps->serverCursorHintVal : -1;
	out->cursor_hint_entity = (out->cursor_hint != SOTA_HINT_NONE && ps->serverCursorHintTrace.entityNum < ENTITYNUM_MAX_NORMAL) ? ps->serverCursorHintTrace.entityNum : -1;
	out->carrying_objective = (ps->powerups[PW_REDFLAG] || ps->powerups[PW_BLUEFLAG]) ? true : false;
	out->disguised          = ps->powerups[PW_OPS_DISGUISED] ? true : false;
	out->view_angles        = Sota_VecOut(ps->viewangles);
	out->spread             = ps->aimSpreadScale / 255.f;

	out->stamina            = Com_Clamp(0.f, 1.f, ps->stats[STAT_SPRINTTIME] / (float)SPRINTTIME);
	out->touching_objective = ent->client->touchingTOI ? ent->client->touchingTOI->s.number : -1;
	out->ammo_max           = Sota_FullLoad(ent, ps->weapon);

	out->stance       = (ps->eFlags & EF_PRONE) ? SOTA_STANCE_PRONE : (ps->pm_flags & PMF_DUCKED) ? SOTA_STANCE_CROUCH : SOTA_STANCE_STAND;
	out->fire_support = ((ps->ammo[WP_ARTY] & NO_AIRSTRIKE) ? SOTA_FS_NO_AIRSTRIKE : 0) | ((ps->ammo[WP_ARTY] & NO_ARTILLERY) ? SOTA_FS_NO_ARTILLERY : 0);

	for (w = WP_KNIFE; w < WP_NUM_WEAPONS; w++)
	{
		int id = Sota_WeaponToAbi(w);
		int k;

		if (id == SOTA_WEAPON_NONE)
		{
			continue;
		}
		if ((ent->client->sess.sessionTeam == TEAM_AXIS || ent->client->sess.sessionTeam == TEAM_ALLIES) && Sota_WeaponDisabled(ent, (weapon_t)w))
		{
			out->restricted_weapons |= 1ull << id;
		}
		if (!COM_BitCheck(ps->weapons, w) || n >= SOTA_MAX_WEAPON_BANK)
		{
			continue;
		}
		for (k = 0; k < n && out->weapons[k].weapon != id; k++)
		{
		}
		if (k < n)
		{
			continue; // a set mode of a weapon already listed
		}
		out->weapons[n].weapon   = id;
		out->weapons[n].clip     = ps->ammoclip[GetWeaponTableData(w)->clipIndex];
		out->weapons[n].reserve  = ps->ammo[GetWeaponTableData(w)->ammoIndex];
		out->weapons[n].clip_max = GetWeaponTableData(w)->useClip ? GetWeaponTableData(w)->maxClip : 0;
		n++;
	}
	out->weapon_count = n;

	// ABI v10 (G85): what the HUD shows of the water
	out->water_level = ent->waterlevel;
	out->air_left    = Com_Clamp(0.f, 1.f, ps->stats[STAT_AIRLEFT] / HOLDBREATHTIME);
	return 0;
}

// --- Team markers and own charges -----------------------------------------------

static int Sota_TeamMarkers(int team, sota_marker_t *out, int max_out)
{
	int    i, n = 0;
	team_t gteam = (team == 1) ? TEAM_AXIS : (team == 2) ? TEAM_ALLIES : TEAM_FREE;

	if (gteam == TEAM_FREE)
	{
		return 0;
	}
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *e = &g_entities[i];
		int       kind;

		if (!e->inuse || e->s.eType != ET_MISSILE)
		{
			continue;
		}
		if (e->s.weapon == WP_LANDMINE && e->s.teamNum % 4 != gteam && G_LandmineSpotted(e))
		{
			kind = SOTA_MARKER_MINE; // an enemy mine the team's Covert Ops spotted
		}
		else if (e->s.weapon == WP_SMOKE_MARKER && e->s.teamNum == gteam)
		{
			kind = (e->parent && e->parent->client && e->parent->client->sess.playerType == PC_FIELDOPS && e->s.otherEntityNum2) ? SOTA_MARKER_ARTILLERY : SOTA_MARKER_AIRSTRIKE;
		}
		else
		{
			continue;
		}
		if (out && n < max_out)
		{
			out[n].kind       = kind;
			out[n].entity_num = e->s.number;
			out[n].origin     = Sota_VecOut(e->r.currentOrigin);
			out[n].time_ms    = (unsigned int)MAX(0, e->s.pos.trTime);
		}
		n++;
	}
	return n;
}

/**
 * A side-effect-free copy of G_CheckDynamitableObjective: the objective the
 * stick would destroy (an enabled enemy objective trigger in its hitbox, or
 * an enemy constructible in its splash) and whether a friendly trigger or
 * partly built friendly constructible frees it. A constructible binds as its
 * objective trigger, the inventory's entry.
 */
static void Sota_DynamiteBinding(gentity_t *stick, team_t team, int *bound, qboolean *blocked)
{
	int       list[MAX_GENTITIES];
	vec3_t    org, mins, maxs;
	int       i, num;
	qboolean  friendly = qfalse;

	*bound   = -1;
	*blocked = qfalse;

	VectorCopy(stick->r.currentOrigin, org);
	SnapVector(org);
	VectorAdd(org, GetWeaponFireTableData(stick->s.weapon)->hitBox[0], mins);
	VectorAdd(org, GetWeaponFireTableData(stick->s.weapon)->hitBox[1], maxs);
	num = trap_EntitiesInBox(mins, maxs, list, MAX_GENTITIES);
	for (i = 0; i < num; i++)
	{
		gentity_t *hit = &g_entities[list[i]];

		if (!(hit->r.contents & CONTENTS_TRIGGER) || hit->s.eType != ET_OID_TRIGGER || !(hit->spawnflags & (AXIS_OBJECTIVE | ALLIED_OBJECTIVE)))
		{
			continue;
		}
		if (hit->target_ent && Q_stricmp(hit->target_ent->classname, "func_explosive"))
		{
			continue;
		}
		if (((hit->spawnflags & AXIS_OBJECTIVE) && team == TEAM_AXIS) || ((hit->spawnflags & ALLIED_OBJECTIVE) && team == TEAM_ALLIES))
		{
			friendly = qtrue;
			continue;
		}
		if (!(hit->spawnflags & 128))
		{
			*bound = hit->s.number;
			return;
		}
	}
	if (friendly)
	{
		*blocked = qtrue;
		return;
	}

	VectorCopy(stick->r.currentOrigin, org);
	org[2] += 4;
	G_TempTraceIgnorePlayersAndBodies();
	num = EntsThatRadiusCanDamage(org, stick->splashRadius, list);
	G_ResetTempTraceIgnoreEnts();
	for (i = 0; i < num; i++)
	{
		gentity_t *hit = &g_entities[list[i]];

		if (hit->s.eType != ET_CONSTRUCTIBLE)
		{
			continue;
		}
		if ((hit->spawnflags & CONSTRUCTIBLE_INVULNERABLE) || (hit->parent && (hit->parent->spawnflags & 8)))
		{
			continue;
		}
		if (!G_ConstructionIsPartlyBuilt(hit))
		{
			continue;
		}
		if (hit->s.teamNum == team)
		{
			*blocked = qtrue;
			return;
		}
		if (hit->constructibleStats.weaponclass < 1 || !hit->parent)
		{
			continue;
		}
		*bound = hit->parent->s.number;
		return;
	}
}

/** A satchel binds to the nearest destructible admitting satchels within its 250 u splash. */
static int Sota_SatchelBinding(gentity_t *satchel, team_t team)
{
	int   i, best = -1;
	float bestDist = 250.f * 250.f;

	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *toi = &g_entities[i];
		gentity_t *t;
		vec3_t    c;
		float     d;

		if (!toi->inuse || toi->s.eType != ET_OID_TRIGGER || (toi->spawnflags & 128) || !(t = toi->target_ent))
		{
			continue;
		}
		if (((toi->spawnflags & AXIS_OBJECTIVE) && team == TEAM_AXIS) || ((toi->spawnflags & ALLIED_OBJECTIVE) && team == TEAM_ALLIES))
		{
			continue;
		}
		if (t->constructibleStats.weaponclass > 1)
		{
			continue; // dynamite only
		}
		Sota_Center(t, c);
		d = DistanceSquared(c, satchel->r.currentOrigin);
		if (d < bestDist)
		{
			bestDist = d;
			best     = toi->s.number;
		}
	}
	return best;
}

static int Sota_OwnExplosives(int botNum, sota_explosive_t *out, int max_out)
{
	int       i, n = 0;
	gentity_t *bot;
	team_t    team;

	if (botNum < 0 || botNum >= MAX_CLIENTS || !s_bot[botNum] || !Sota_ClientValid(botNum))
	{
		return -1;
	}
	bot  = &g_entities[botNum];
	team = bot->client->sess.sessionTeam;
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t        *e = &g_entities[i];
		sota_explosive_t x;
		qboolean         blocked = qfalse;

		if (!e->inuse || e->s.eType != ET_MISSILE || (e->s.weapon != WP_DYNAMITE && e->s.weapon != WP_SATCHEL) || e->parent != bot)
		{
			continue;
		}
		Com_Memset(&x, 0, sizeof(x));
		x.entity_num = e->s.number;
		x.weapon     = Sota_WeaponToAbi(e->s.weapon);
		x.origin     = Sota_VecOut(e->r.currentOrigin);
		if (e->s.weapon == WP_DYNAMITE)
		{
			x.armed = (e->think == G_ExplodeMissile) ? true : false;
			Sota_DynamiteBinding(e, team, &x.bound_objective, &blocked);
			x.friendly_block = blocked ? true : false;
		}
		else
		{
			x.bound_objective = Sota_SatchelBinding(e, team);
		}
		if (out && n < max_out)
		{
			out[n] = x;
		}
		n++;
	}
	return n;
}

/**
 * v9 (G76): one console line from the library, newline-terminated and at most
 * SOTA_PRINT_MAX bytes (the library splits longer text). trap_Printf takes it
 * as is: no format, so a '%' in a bot's name is printed, not expanded, and
 * the server log and an rcon reply carry it.
 */
static void Sota_Print(const char *text)
{
	if (text && text[0])
	{
		trap_Printf(text);
	}
}

/**
 * ABI v11 (round 28, G87): the contents at a point as SOTA_CONTENT_* bits.
 * Water only, of the liquids; slime, lava and the rest are not reported.
 */
static unsigned int Sota_PointContents(sota_vec3_t point)
{
	vec3_t       p;
	int          contents;
	unsigned int out = 0;

	Sota_VecIn(point, p);
	contents = trap_PointContents(p, -1);
	if (contents & CONTENTS_WATER)
	{
		out |= SOTA_CONTENT_WATER;
	}
	if (contents & (MASK_SOLID | CONTENTS_PLAYERCLIP))
	{
		out |= SOTA_CONTENT_SOLID;
	}
	return out;
}

static const sota_engine_vtable_t s_engine =
{
	Sota_TimeMs,
	Sota_Trace,
	Sota_EntityQuery,
	Sota_CvarGet,
	Sota_CvarSet,
	Sota_AddBot,
	Sota_RemoveBot,
	Sota_SetBotInput,
	Sota_BotCommand,
	Sota_RoundInfo,
	Sota_ObjectiveInventory,
	Sota_BotSelfState,
	Sota_TeamMarkers,
	Sota_OwnExplosives,
	Sota_SetLoadout,
	Sota_Print,
	Sota_PointContents,
};

// ---------------------------------------------------------------------------
// Loading and lifecycle
// ---------------------------------------------------------------------------

static qboolean Sota_TryLoad(const char *path)
{
	typedef const sota_library_api_t *(*getApi_t)(void);
	getApi_t get;

	s_dll = SOTA_DLOPEN(path);
	if (!s_dll)
	{
		return qfalse;
	}
	get = (getApi_t)SOTA_DLSYM(s_dll, "sotabot_get_api");
	if (!get || !(s_api = get()))
	{
		G_Printf(S_COLOR_RED "sotabot: %s exports no sotabot_get_api\n", path);
		SOTA_DLCLOSE(s_dll);
		s_dll = NULL;
		s_api = NULL;
		return qfalse;
	}
	G_Printf("sotabot: loaded %s\n", path);
	return qtrue;
}

/** The library from sotabot_path, the base and home paths, ./, $HOME/sotabot, then the system loader. */
static qboolean Sota_Load(void)
{
	char       base[MAX_OSPATH], home[MAX_OSPATH];
	const char *env = getenv("HOME");

	trap_Cvar_VariableStringBuffer("fs_basepath", base, sizeof(base));
	trap_Cvar_VariableStringBuffer("fs_homepath", home, sizeof(home));
	return Sota_TryLoad(va("%s/%s", g_SotabotPath.string, SOTA_LIB_NAME))
	       || (*base && Sota_TryLoad(va("%s/%s/%s", base, g_SotabotPath.string, SOTA_LIB_NAME)))
	       || (*home && Sota_TryLoad(va("%s/%s/%s", home, g_SotabotPath.string, SOTA_LIB_NAME)))
	       || Sota_TryLoad(va("./%s", SOTA_LIB_NAME))
	       || (env && Sota_TryLoad(va("%s/sotabot/%s", env, SOTA_LIB_NAME)))
	       || Sota_TryLoad(SOTA_LIB_NAME);
}

static void Sota_Unload(void)
{
	if (s_ready && s_api && s_api->shutdown)
	{
		s_api->shutdown();
	}
	if (s_dll)
	{
		SOTA_DLCLOSE(s_dll);
	}
	s_dll   = NULL;
	s_api   = NULL;
	s_ready = qfalse;
	trap_Cvar_Set("sotabot_playing", "0");
}

/** Loads the library and tells it which connected clients are its bots (the SOTABOT<NN> guid). */
static qboolean Sota_Start(void)
{
	int i, rc;

	if (s_ready)
	{
		return qtrue;
	}
	Com_Memset(s_bot, 0, sizeof(s_bot));
	Com_Memset(s_prevButtons, 0, sizeof(s_prevButtons));
	Com_Memset(s_remembered, 0, sizeof(s_remembered));
	if (!Sota_Load())
	{
		G_Printf(S_COLOR_RED "sotabot: could not load %s (sotabot_path \"%s\")\n", SOTA_LIB_NAME, g_SotabotPath.string);
		return qfalse;
	}
	rc = s_api->init ? s_api->init(&s_engine, SOTA_ABI_VERSION) : -1;
	if (rc != 0)
	{
		G_Printf(S_COLOR_RED "sotabot: library refused ABI version %u (init returned %d); no bots\n", SOTA_ABI_VERSION, rc);
		SOTA_DLCLOSE(s_dll);
		s_dll = NULL;
		s_api = NULL;
		return qfalse;
	}
	s_ready = qtrue;
	for (i = 0; i < level.maxclients; i++)
	{
		if (Sota_ClientValid(i) && (g_entities[i].r.svFlags & SVF_BOT) && Sota_IsSotabot(i))
		{
			s_bot[i] = qtrue;
			if (s_api->notify_client)
			{
				s_api->notify_client(i, true, true);
			}
		}
	}
	return qtrue;
}

void Sotabot_Interface_Init(void)
{
	if (!g_SotabotEnable.integer)
	{
		return;
	}
	Sota_Start();
}

void Sotabot_Interface_Shutdown(void)
{
	Sota_Unload();
}

void Sotabot_Interface_Update(void)
{
	int i, playing = 0;

	if (!s_ready || !s_api->update)
	{
		return;
	}
	s_api->update(level.time);
	for (i = 0; i < level.maxclients; i++)
	{
		char buf[MAX_STRING_CHARS];

		if (!s_bot[i] || !g_entities[i].inuse)
		{
			continue;
		}
		// a bot reads no server commands: drain them, or its queue overflows and the server drops it
		while (trap_BotGetServerCommand(i, buf, sizeof(buf)))
		{
		}
		if (Sota_ClientValid(i))
		{
			playing++;
		}
	}
	if (playing != g_SotabotPlaying.integer)
	{
		trap_Cvar_Set("sotabot_playing", va("%d", playing));
	}
}

/** `sotabot load|unload|reload` here; `status` prints the glue's line, then
 *  goes to the library with everything else (ABI v9: the library prints the reply). */
void Sotabot_Interface_ConsoleCommand(void)
{
	char       args[16][MAX_TOKEN_CHARS];
	const char *argv[16];
	int        argc = MIN(trap_Argc(), 16);
	int        i;

	for (i = 0; i < argc; i++)
	{
		trap_Argv(i, args[i], sizeof(args[i]));
		argv[i] = args[i];
	}
	if (argc >= 2 && !Q_stricmp(argv[1], "load"))
	{
		G_Printf(Sota_Start() ? "sotabot: running\n" : "sotabot: not loaded\n");
		return;
	}
	if (argc >= 2 && !Q_stricmp(argv[1], "unload"))
	{
		Sota_Unload();
		G_Printf("sotabot: unloaded\n");
		return;
	}
	if (argc >= 2 && !Q_stricmp(argv[1], "reload"))
	{
		Sota_Unload();
		G_Printf(Sota_Start() ? "sotabot: reloaded\n" : "sotabot: not loaded\n");
		return;
	}
	if (!s_ready)
	{
		G_Printf("sotabot: library not loaded (sotabot_enable %d); use 'sotabot load'\n", g_SotabotEnable.integer);
		return;
	}
	if (argc >= 2 && !Q_stricmp(argv[1], "status"))
	{
		// the glue's line; the library's report follows (G76)
		G_Printf("sotabot: loaded, ABI v%u, %s bots playing\n", SOTA_ABI_VERSION, g_SotabotPlaying.string);
	}
	// The library sees the subcommand onwards (argv[0] here is "sotabot") and
	// prints its own confirmation or error through print (ABI v9, G76).
	if (s_api->console_command)
	{
		(void)s_api->console_command(argc - 1, argv + 1);
	}
}

// ---------------------------------------------------------------------------
// Event feed (game -> library), queued library-side
// ---------------------------------------------------------------------------

static void Sota_InitEvent(sota_event_t *ev, int type)
{
	Com_Memset(ev, 0, sizeof(*ev));
	ev->event         = type;
	ev->entity_num    = -1;
	ev->other_entity  = -1;
	ev->other_entity2 = -1;
	ev->weapon        = SOTA_WEAPON_NONE;
	ev->time_ms       = (unsigned int)level.time;
}

static void Sota_Send(const sota_event_t *ev)
{
	if (s_ready && s_api->notify_event)
	{
		s_api->notify_event(ev);
	}
}

void Sotabot_Event_ClientConnected(int clientNum, qboolean isBot)
{
	qboolean mine;

	if (!s_ready || !s_api->notify_client)
	{
		return;
	}
	mine = isBot && Sota_IsSotabot(clientNum);
	if (mine)
	{
		s_bot[clientNum] = qtrue;
	}
	s_api->notify_client(clientNum, true, mine ? true : false);
}

void Sotabot_Event_ClientDisconnected(int clientNum)
{
	if (clientNum < 0 || clientNum >= MAX_CLIENTS)
	{
		return;
	}
	if (s_ready && s_api->notify_client)
	{
		s_api->notify_client(clientNum, false, s_bot[clientNum] ? true : false);
	}
	s_bot[clientNum]         = qfalse;
	s_prevButtons[clientNum] = 0;
}

void Sotabot_Event_Obituary(gentity_t *victim, gentity_t *killer, int meansOfDeath)
{
	sota_event_t ev;

	if (!s_ready || !victim)
	{
		return;
	}
	Sota_InitEvent(&ev, SOTA_EVENT_OBITUARY);
	ev.other_entity  = victim->s.number;
	ev.other_entity2 = killer ? killer->s.number : -1;
	ev.parm          = meansOfDeath;
	if (killer && killer->client)
	{
		ev.weapon = Sota_HeldWeapon(killer);
	}
	ev.origin = Sota_VecOut(victim->r.currentOrigin);
	Sota_Send(&ev);
}

void Sotabot_Event_Damage(gentity_t *target, gentity_t *attacker, int damage)
{
	sota_event_t ev;

	if (!s_ready || !target || !target->client || damage <= 0)
	{
		return;
	}
	Sota_InitEvent(&ev, SOTA_EVENT_PAIN);
	ev.entity_num   = target->s.number;
	ev.other_entity = (attacker && attacker->client) ? attacker->s.number : -1;
	ev.parm         = target->health;
	ev.origin       = Sota_VecOut(target->r.currentOrigin);
	Sota_Send(&ev);
}

void Sotabot_Event_Revive(gentity_t *revived, gentity_t *medic)
{
	sota_event_t ev;

	if (!s_ready || !revived)
	{
		return;
	}
	Sota_InitEvent(&ev, SOTA_EVENT_PLAYER_REVIVE);
	ev.entity_num   = medic ? medic->s.number : -1;
	ev.other_entity = revived->s.number;
	ev.origin       = Sota_VecOut(revived->r.currentOrigin);
	Sota_Send(&ev);
}

/**
 * The pmove events a client's own play raises (ClientEvents): weapon fire
 * and the movement sounds anyone nearby hears.
 */
void Sotabot_Event_ClientEvent(gentity_t *ent, int event, int eventParm)
{
	sota_event_t ev;
	int          type;

	if (!s_ready || !ent || !ent->client)
	{
		return;
	}
	switch (event)
	{
	case EV_FIRE_WEAPON:          type = SOTA_EVENT_FIRE_WEAPON; break;
	case EV_FIRE_WEAPONB:         type = SOTA_EVENT_FIRE_WEAPON_ALT; break;
	case EV_FIRE_WEAPON_LASTSHOT: type = SOTA_EVENT_FIRE_WEAPON_LASTSHOT; break;
	case EV_FIRE_WEAPON_MG42:     type = SOTA_EVENT_FIRE_WEAPON_MG42; break;
	case EV_FIRE_WEAPON_MOUNTEDMG42: type = SOTA_EVENT_FIRE_WEAPON_MOUNTED_MG; break;
	case EV_FIRE_WEAPON_AAGUN:    type = SOTA_EVENT_FIRE_WEAPON_AA; break;
	case EV_FOOTSTEP:             type = SOTA_EVENT_FOOTSTEP; break;
	case EV_FOOTSPLASH:           type = SOTA_EVENT_FOOTSPLASH; break;
	case EV_SWIM:                 type = SOTA_EVENT_SWIM; break;
	case EV_FALL_SHORT:
	case EV_FALL_MEDIUM:
	case EV_FALL_FAR:
	case EV_FALL_NDIE:
	case EV_FALL_DMG_10:
	case EV_FALL_DMG_15:
	case EV_FALL_DMG_25:
	case EV_FALL_DMG_50:          type = SOTA_EVENT_FALL; break;
	default:                      return;
	}
	Sota_InitEvent(&ev, type);
	ev.entity_num = ent->s.number;
	ev.parm       = eventParm;
	ev.weapon     = Sota_HeldWeapon(ent);
	ev.origin     = Sota_VecOut(ent->r.currentOrigin);
	Sota_Send(&ev);
}

void Sotabot_Event_Explosion(gentity_t *missile, gentity_t *hit, const vec3_t origin)
{
	sota_event_t ev;

	if (!s_ready || !missile)
	{
		return;
	}
	Sota_InitEvent(&ev, SOTA_EVENT_EXPLOSION);
	ev.entity_num   = (missile->parent && missile->parent->client) ? missile->parent->s.number : -1;
	ev.other_entity = hit ? hit->s.number : -1;
	ev.weapon       = Sota_WeaponToAbi(missile->s.weapon);
	ev.origin       = Sota_VecOut(origin);
	Sota_Send(&ev);
}

/** A voice chat as its hearers hear it: the speaker and the call. */
void Sotabot_Event_Voice(gentity_t *speaker, const char *id)
{
	sota_event_t ev;

	if (!s_ready || !speaker || !speaker->client || !id)
	{
		return;
	}
	Sota_InitEvent(&ev, SOTA_EVENT_VOICE);
	ev.entity_num = speaker->s.number;
	ev.origin     = Sota_VecOut(speaker->r.currentOrigin);
	if (!Q_stricmp(id, "NeedAmmo"))
	{
		ev.parm = SOTA_VOICE_NEED_AMMO;
	}
	else if (!Q_stricmp(id, "Medic"))
	{
		ev.parm = SOTA_VOICE_NEED_MEDIC;
	}
	else if (!Q_stricmp(id, "NeedEngineer"))
	{
		ev.parm = SOTA_VOICE_NEED_ENGINEER;
	}
	else if (!Q_stricmp(id, "NeedBackup"))
	{
		ev.parm = SOTA_VOICE_NEED_BACKUP;
	}
	else
	{
		ev.parm = SOTA_VOICE_OTHER;
	}
	Sota_Send(&ev);
}

/**
 * Every map-script event passes G_Script_ScriptEvent: the id is the
 * entity's script name, the event and its parameter. No activator reaches
 * this choke point, so the team is 0 and WorldModel takes the team the
 * transition implies (integration.md §6).
 */
void Sotabot_Event_ScriptTrigger(gentity_t *ent, const char *eventStr, const char *params)
{
	char id[64];

	if (!s_ready || !s_api->notify_trigger || !ent || !eventStr)
	{
		return;
	}
	Com_sprintf(id, sizeof(id), "%s %s %s", ent->scriptName ? ent->scriptName : "", eventStr, params ? params : "");
	s_api->notify_trigger(id, 0, -1);
}

#endif // FEATURE_SOTABOT
