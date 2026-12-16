/*
===========================================================================
Precompile Shaders - DevoJK's lighting prebaker

A small window that bakes DevoGI lighting for many maps at once, outside the
game, so nobody has to sit through a bake while a map loads.

  - It looks next to itself for the game (eternaljk.x86_64.exe, base/,
    EternalJK/) and for mapcompiler.exe, which does the actual baking.
  - It lists every map it finds: inside the pk3 files in base/ and EternalJK/
    (the original game, and any map pack someone downloaded) and loose .bsp
    files in their maps/ folders.
  - Tick High spec and/or Low spec for the maps you want and press EQ bake for
    extreme quality (hours per map, big files: the best light, use it when disk
    space and time allow it), or Bake for the game's own normal quality. Fast bake
    is only for testing changes: it looks very bad, so it asks before it starts.
    The game uses EQ and fast bakes whatever the player's quality settings.
    Delete moves the ticked bakes to the Recycle Bin.
    The maps are baked one after the other into EternalJK/maps/, with exactly
    the settings from EternalJK/eternaljk.cfg, so the game picks the files up
    as if it had baked them itself.

High spec is r_devoGI_live 1 (live sun and light sources, files named
<map>_HI_GI.DAT), low spec is r_devoGI_live 0 (everything baked, <map>_LO_GI.DAT).
Bakes saved under the old names (<map>.live.devogi, <map>.devogi) get the new names
when the window opens. The Delete button moves the ticked bakes to the
Recycle Bin. While it bakes, the computer doesn't go to sleep (like a video
player). Hovering over a button or box for a moment explains it.

Maps made for rend2 bring their own HDR lighting (maps/<name>/*.hdr, *.raw). The
game leaves DevoGI off for those, so they're marked in the list and left out of
"All" - baking them would only make files the game never uses.

It looks like a Windows 95 program: classic controls, the MS Sans Serif font and
a frame and title bar it draws itself (see "The Windows 95 look").

It's one file of plain Win32 on purpose: easy to read, easy to change, nothing
to install. Build it with the rest of DevoQ3Map2 (tools/precompile).

DevoJK by Devoted, GPLv2.
===========================================================================
*/

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#pragma comment( lib, "comctl32.lib" )
#pragma comment( lib, "uxtheme.lib" )
#pragma comment( lib, "powrprof.lib" )
#include <powrprof.h>
#include <uxtheme.h>
// (no Common Controls 6 manifest on purpose: the controls keep their classic look)

// ---------------------------------------------------------------------------
// Little helpers
// ---------------------------------------------------------------------------

static std::string Lower( std::string s )
{
	for ( char &c : s )
		c = (char)tolower( (unsigned char)c );
	return s;
}

static bool EndsWith( const std::string &s, const char *tail )
{
	const size_t n = strlen( tail );
	return s.size() >= n && s.compare( s.size() - n, n, tail ) == 0;
}

static bool FileExists( const std::string &path )
{
	const DWORD a = GetFileAttributesA( path.c_str() );
	return a != INVALID_FILE_ATTRIBUTES && !( a & FILE_ATTRIBUTE_DIRECTORY );
}

static std::string ExeFolder()
{
	char path[MAX_PATH];
	GetModuleFileNameA( NULL, path, MAX_PATH );
	std::string s = path;
	return s.substr( 0, s.find_last_of( "\\/" ) );
}

// ---------------------------------------------------------------------------
// Finding the maps
//
// A pk3 is a zip file. All we need is the list of names inside, and a zip keeps
// that list (the "central directory") at its very end, so we read just that.
// ---------------------------------------------------------------------------

static std::vector<std::string> ZipNames( const std::string &path )
{
	std::vector<std::string> names;
	FILE *f = fopen( path.c_str(), "rb" );
	if ( !f )
		return names;
	// 64-bit positions: texture packs are often bigger than 2 GB
	_fseeki64( f, 0, SEEK_END );
	const long long size = _ftelli64( f );
	if ( size < 22 ) {
		fclose( f );
		return names;
	}
	// the end record sits in the last 22 bytes, plus up to 64k of zip comment
	const long tail = (long)std::min( size, 65536LL + 22LL );
	std::vector<unsigned char> buf( tail );
	_fseeki64( f, size - tail, SEEK_SET );
	if ( fread( buf.data(), 1, tail, f ) != (size_t)tail ) {
		fclose( f );
		return names;
	}
	long end = -1;
	for ( long i = tail - 22; i >= 0; i-- ) {
		if ( buf[i] == 0x50 && buf[i + 1] == 0x4b && buf[i + 2] == 0x05 && buf[i + 3] == 0x06 ) {
			end = i;
			break;
		}
	}
	if ( end < 0 ) {
		fclose( f );
		return names;
	}
	auto u16 = []( const unsigned char *p ) { return (unsigned)( p[0] | ( p[1] << 8 ) ); };
	auto u32 = []( const unsigned char *p ) { return (unsigned)( p[0] | ( p[1] << 8 ) | ( p[2] << 16 ) | ( (unsigned)p[3] << 24 ) ); };
	auto u64 = [&]( const unsigned char *p ) { return (unsigned long long)u32( p ) | ( (unsigned long long)u32( p + 4 ) << 32 ); };
	unsigned long long count = u16( &buf[end + 10] );
	unsigned long long dirSize = u32( &buf[end + 12] );
	unsigned long long dirOffset = u32( &buf[end + 16] );
	// zip64 (over 4 GB or 65535 files): the real numbers sit in the zip64 end record,
	// which the locator right before the end record points to
	if ( ( count == 0xffff || dirSize == 0xffffffffu || dirOffset == 0xffffffffu ) && end >= 20
		&& u32( &buf[end - 20] ) == 0x07064b50 ) {
		unsigned char rec[56];
		_fseeki64( f, (long long)u64( &buf[end - 12] ), SEEK_SET );
		if ( fread( rec, 1, sizeof( rec ), f ) == sizeof( rec ) && u32( rec ) == 0x06064b50 ) {
			count = u64( rec + 32 );
			dirSize = u64( rec + 40 );
			dirOffset = u64( rec + 48 );
		}
	}
	if ( dirSize > 256ull * 1024 * 1024 || dirOffset + dirSize > (unsigned long long)size ) {
		fclose( f );
		return names;		// not a zip we understand: skip it rather than fail
	}

	std::vector<unsigned char> dir( (size_t)dirSize );
	_fseeki64( f, (long long)dirOffset, SEEK_SET );
	if ( fread( dir.data(), 1, dirSize, f ) != dirSize ) {
		fclose( f );
		return names;
	}
	fclose( f );

	size_t p = 0;
	for ( unsigned long long i = 0; i < count && p + 46 <= dir.size(); i++ ) {
		if ( u32( &dir[p] ) != 0x02014b50 )
			break;
		const unsigned nameLen = u16( &dir[p + 28] ), extraLen = u16( &dir[p + 30] ), commentLen = u16( &dir[p + 32] );
		if ( p + 46 + nameLen > dir.size() )
			break;
		names.emplace_back( (const char *)&dir[p + 46], nameLen );
		p += 46 + nameLen + extraLen + commentLen;
	}
	return names;
}

struct MapEntry {
	std::string bsp;		// path inside the game, e.g. maps/mp/ffa3.bsp
	std::string source;		// where it was found, e.g. assets0.pk3
	bool rend2 = false;		// brings its own rend2 lighting (see IsRend2)
};

// every file name seen in the pk3s and folders, lower case (for the rend2 check)
static std::vector<std::string> g_allFiles;

/*
rend2 keeps a map's own lighting next to it, in maps/<map name>/ (just the name,
no mp/): HDR lightmaps (lm_0000.hdr), the light grid and vertex light (.raw). The
game's renderer checks the same.
*/
static bool IsRend2( const std::string &bsp )
{
	std::string name = Lower( bsp.substr( 0, bsp.size() - 4 ) );
	name = name.substr( name.find_last_of( '/' ) + 1 );
	const std::string dir = "maps/" + name + "/";
	// reflection probes alone (cubemaps/<map name>/) don't count: PBR texture packs add
	// them for the original maps, whose lighting is still the old one
	for ( const std::string &f : g_allFiles ) {
		if ( f.compare( 0, dir.size(), dir ) == 0 && ( EndsWith( f, ".hdr" ) || EndsWith( f, ".raw" ) ) )
			return true;
	}
	return false;
}

static void FindLooseMaps( const std::string &root, const std::string &rel, std::map<std::string, MapEntry> &out, const std::string &label )
{
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA( ( root + "\\" + rel + "\\*" ).c_str(), &fd );
	if ( h == INVALID_HANDLE_VALUE )
		return;
	do {
		const std::string name = fd.cFileName;
		if ( name == "." || name == ".." )
			continue;
		const std::string sub = rel + "/" + name;
		if ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) {
			FindLooseMaps( root, sub, out, label );
			continue;
		}
		g_allFiles.push_back( Lower( sub ) );
		if ( EndsWith( Lower( name ), ".bsp" ) ) {
			const std::string key = Lower( sub );
			if ( !out.count( key ) )
				out[key] = { sub, label };
		}
	} while ( FindNextFileA( h, &fd ) );
	FindClose( h );
}

/*
The pk3 files of a folder in the order the game reads them: alphabetical, ignoring
case (the engine's FS_PathCmp), each one overriding the ones before it. That is why
texture packs are named zzz_something.pk3.
*/
static std::vector<std::string> SortedPaks( const std::string &dir )
{
	std::vector<std::string> paks;
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA( ( dir + "\\*.pk3" ).c_str(), &fd );
	if ( h != INVALID_HANDLE_VALUE ) {
		do {
			if ( !( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
				paks.push_back( fd.cFileName );
		} while ( FindNextFileA( h, &fd ) );
		FindClose( h );
	}
	std::sort( paks.begin(), paks.end(), []( const std::string &a, const std::string &b ) {
		for ( size_t i = 0;; i++ ) {
			int ca = i < a.size() ? (unsigned char)a[i] : 0, cb = i < b.size() ? (unsigned char)b[i] : 0;
			if ( ca >= 'a' && ca <= 'z' ) ca -= 'a' - 'A';
			if ( cb >= 'a' && cb <= 'z' ) cb -= 'a' - 'A';
			if ( ca != cb ) return ca < cb;
			if ( !ca ) return false;
		}
	} );
	return paks;
}

// every map in base/ and EternalJK/, pk3s and loose files; later folders win, like in the game
static std::vector<MapEntry> FindMaps( const std::string &game )
{
	std::map<std::string, MapEntry> found;
	for ( const char *folder : { "base", "EternalJK" } ) {
		const std::string dir = game + "\\" + folder;
		for ( const std::string &pk3 : SortedPaks( dir ) ) {
			for ( const std::string &n : ZipNames( dir + "\\" + pk3 ) ) {
				const std::string l = Lower( n );
				g_allFiles.push_back( l );
				if ( l.compare( 0, 5, "maps/" ) == 0 && EndsWith( l, ".bsp" ) )
					found[l] = { n, pk3 };
			}
		}
		FindLooseMaps( dir, "maps", found, std::string( folder ) + " folder" );
		FindLooseMaps( dir, "cubemaps", found, "" );	// only notes the files, for the rend2 check
	}
	std::vector<MapEntry> maps;
	for ( auto &kv : found ) {
		kv.second.rend2 = IsRend2( kv.second.bsp );
		maps.push_back( kv.second );
	}
	return maps;
}

// ---------------------------------------------------------------------------
// The player's settings: the baked file must be made with exactly the values the
// game will use, or the game would call it out of date and bake again. So the
// compiler gets every DevoGI setting from eternaljk.cfg (or the game's default).
// ---------------------------------------------------------------------------

struct Setting {
	const char *cvar;
	const char *flag;		// compiler option
	const char *def;		// the game's default
};

static const Setting kSettings[] = {
	{ "r_devoGI_scale",			"-scale",			"12" },
	{ "r_devoGI_rays",			"-rays",			"128" },
	{ "r_devoGI_bounces",		"-bounces",			"16" },
	{ "r_devoGI_liveBounces",	"-livebounces",		"24" },
	{ "r_devoGI_liveSky",		"-livesky",			"6" },
	{ "r_devoGI_lampBoost",		"-lampboost",		"1.5" },
	{ "r_devoGI_normalMaps",	"-normalmaps",		"1" },
	{ "r_devoGI_aa",			"-aa",				"2.0" },
	{ "r_devoGI_sheen",			"-sheen",			"0.12" },
	{ "r_devoGI_intensity",		"-intensity",		"1.0" },
	{ "r_devoGI_exposure",		"-exposure",		"1.0" },
	{ "r_devoGI_sky",			"-sky",				"0.5" },
	{ "r_devoGI_saturation",	"-saturation",		"1.6" },
	{ "r_devoGI_ao",			"-ao",				"1.6" },
	{ "r_devoGI_aoDistance",	"-aodistance",		"256" },
	{ "r_devoGI_aoDirect",		"-aodirect",		"0.15" },
	{ "r_devoLights_glow",		"-glow",			"4000" },
	{ "r_devoGI_relight",		"-relight",			"1" },
	{ "r_devoGI_entityLights",	"-entitylights",	"1" },
	{ "r_devoGI_threads",		"-threads",			"0" },
};

static std::map<std::string, std::string> ReadConfig( const std::string &path )
{
	std::map<std::string, std::string> cvars;
	FILE *f = fopen( path.c_str(), "r" );
	if ( !f )
		return cvars;
	char line[1024];
	while ( fgets( line, sizeof( line ), f ) ) {
		// seta name "value"
		char cmd[32], name[256], value[512];
		if ( sscanf( line, "%31s %255s \"%511[^\"]\"", cmd, name, value ) == 3 && ( !_stricmp( cmd, "seta" ) || !_stricmp( cmd, "set" ) ) )
			cvars[Lower( name )] = value;
	}
	fclose( f );
	return cvars;
}

static std::string CompilerSettings( const std::map<std::string, std::string> &cfg )
{
	std::string args;
	for ( const Setting &s : kSettings ) {
		auto it = cfg.find( Lower( s.cvar ) );
		args += " ";
		args += s.flag;
		args += " ";
		args += it != cfg.end() ? it->second : s.def;
	}
	auto gpu = cfg.find( "r_devogi_gpu" );
	if ( gpu != cfg.end() && atoi( gpu->second.c_str() ) == 0 )
		args += " -nogpu";
	return args;
}

// ---------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------

enum {
	ID_LIST = 100, ID_DELETE, ID_FASTBAKE, ID_EQBAKE, ID_PREBAKE, ID_EXIT, ID_ALL, ID_NONE, ID_STATUS, ID_SETTINGS,
	ID_SET_TRAY, ID_TRAY_OPEN, ID_TRAY_EXIT, ID_PROGRESS, ID_SET_SLEEP, ID_SLEEP_NOW, ID_GUESS,
	WM_TRAY = WM_APP + 50,		// the tray icon was clicked (lParam = the mouse message)
	WM_BAKE_ROW = WM_APP + 1,	// wParam = row, lParam = new status text (heap, freed by the UI)
	WM_BAKE_LINE,				// lParam = the compiler's latest output line (heap)
	WM_BAKE_DONE,
	WM_CHECK_ROW,				// wParam = row, lParam = 1 high spec changed | 2 low spec changed
	WM_CHECK_PROGRESS,			// wParam = maps checked, lParam = maps to check
	WM_CHECK_DONE,
	WM_BAKE_PROGRESS,			// wParam = the whole prebake's progress, 0 .. 1000
};

static HWND g_wnd, g_list, g_delete, g_fastbake, g_eqbake, g_prebake, g_exit, g_all, g_none, g_status, g_settings, g_progress, g_tips, g_guess;
// "Guess missing lights": bake with -guesslights (old maps only). Starts unticked every time,
// so a map lit for DevoJK never gets guessed lights by accident.
static volatile bool g_guessLights;
enum { BAKE_NORMAL, BAKE_EXTREME, BAKE_FAST };
static int g_kind;			// the kind of bake that is running

/*
The progress bar covers the whole prebake: every map and spec is one step, and the
step that is running fills its part with the percentage the compiler prints.
*/
static int g_stepsTotal, g_stepsDone;

/*
Close to tray (Settings button): closing the window hides it in the notification
area instead of quitting, so a long bake goes on out of the way. A click on the icon
brings the window back; its menu has Open and Exit. Remembered in
"Precompile Shaders.ini" next to the program.
*/
static bool g_closeToTray;
/*
Go to sleep after the bake (Settings button): when a bake finishes, a little window
counts down 30 seconds and then puts the computer to sleep, unless Cancel is pressed.
(While a bake runs the computer never sleeps, see StayAwake.) Also remembered in
"Precompile Shaders.ini".
*/
static bool g_sleepAfterBake;
static bool g_inTray;
static bool g_quitting;
static NOTIFYICONDATAA g_tray;

static std::string SettingsFile()
{
	return ExeFolder() + "\\Precompile Shaders.ini";
}

static void LoadSettings()
{
	g_closeToTray = GetPrivateProfileIntA( "Settings", "CloseToTray", 0, SettingsFile().c_str() ) != 0;
	g_sleepAfterBake = GetPrivateProfileIntA( "Settings", "SleepAfterBake", 0, SettingsFile().c_str() ) != 0;
}

static void SaveSettings()
{
	WritePrivateProfileStringA( "Settings", "CloseToTray", g_closeToTray ? "1" : "0", SettingsFile().c_str() );
	WritePrivateProfileStringA( "Settings", "SleepAfterBake", g_sleepAfterBake ? "1" : "0", SettingsFile().c_str() );
}

static void TrayTip( const char *text )
{
	if ( !g_inTray )
		return;
	g_tray.uFlags = NIF_TIP;
	snprintf( g_tray.szTip, sizeof( g_tray.szTip ), "Precompile Shaders - %s", text );
	Shell_NotifyIconA( NIM_MODIFY, &g_tray );
}

static void ToTray()
{
	if ( g_inTray )
		return;
	memset( &g_tray, 0, sizeof( g_tray ) );
	g_tray.cbSize = sizeof( g_tray );
	g_tray.hWnd = g_wnd;
	g_tray.uID = 1;
	g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
	g_tray.uCallbackMessage = WM_TRAY;
	g_tray.hIcon = (HICON)GetClassLongPtrA( g_wnd, GCLP_HICONSM );
	if ( !g_tray.hIcon )
		g_tray.hIcon = (HICON)GetClassLongPtrA( g_wnd, GCLP_HICON );
	snprintf( g_tray.szTip, sizeof( g_tray.szTip ), "Precompile Shaders" );
	if ( Shell_NotifyIconA( NIM_ADD, &g_tray ) ) {
		g_inTray = true;
		ShowWindow( g_wnd, SW_HIDE );
	}
}

static void FromTray()
{
	if ( g_inTray ) {
		Shell_NotifyIconA( NIM_DELETE, &g_tray );
		g_inTray = false;
	}
	ShowWindow( g_wnd, SW_SHOW );
	ShowWindow( g_wnd, SW_RESTORE );
	SetForegroundWindow( g_wnd );
}
static std::string g_game, g_compiler;
static std::vector<MapEntry> g_maps;
static HANDLE g_worker;
static volatile LONG g_cancel;
static HANDLE g_child;		// the compiler process that is running right now

static std::string OutputName( const MapEntry &m, bool live )
{
	std::string base = m.bsp.substr( 0, m.bsp.size() - 4 );	// without .bsp
	return g_game + "\\EternalJK\\" + base + ( live ? "_HI_GI.DAT" : "_LO_GI.DAT" );
}

// a bake from before the files got their new names: give it the new name
static void RenameOldBakes( const MapEntry &m )
{
	const std::string base = g_game + "\\EternalJK\\" + m.bsp.substr( 0, m.bsp.size() - 4 );
	for ( int live = 0; live < 2; live++ ) {
		const std::string old = base + ( live ? ".live.devogi" : ".devogi" ), now = OutputName( m, live != 0 );
		if ( FileExists( old ) && !FileExists( now ) )
			MoveFileA( old.c_str(), now.c_str() );
	}
}

static const char *kRend2Status = "Rend2 map, *.HDR and *.RAW detected, not recommended to bake";

static std::string StatusOf( const MapEntry &m )
{
	if ( m.rend2 )
		return kRend2Status;
	const bool high = FileExists( OutputName( m, true ) ), low = FileExists( OutputName( m, false ) );
	if ( high && low )
		return "high + low";
	if ( high )
		return "high";
	if ( low )
		return "low";
	return "-";
}

static void SetRow( int row, int column, const std::string &text )
{
	ListView_SetItemText( g_list, row, column, (LPSTR)text.c_str() );
}

static void PostText( UINT msg, WPARAM w, const std::string &text )
{
	PostMessageA( g_wnd, msg, w, (LPARAM)_strdup( text.c_str() ) );
}

// runs the compiler for one map and one mode; true when it finished well
static bool BakeOne( const MapEntry &m, bool live, const std::string &settings )
{
	const std::string out = OutputName( m, live );
	// make sure the target folder exists (maps/mp/ etc.)
	for ( size_t i = g_game.size() + 1; ( i = out.find( '\\', i ) ) != std::string::npos; i++ )
		CreateDirectoryA( out.substr( 0, i ).c_str(), NULL );

	std::string cmd = "\"" + g_compiler + "\" -game ja -fs_basepath \"" + g_game + "\" -fs_game EternalJK -devogi"
		+ ( live ? " -live" : "" ) + settings + ( g_kind == BAKE_EXTREME ? " -extreme" : g_kind == BAKE_FAST ? " -fast" : "" )
		+ ( g_guessLights ? " -guesslights" : "" ) + " -out \"" + out + "\" " + m.bsp;

	// the compiler's output comes back through a pipe, so the window can show its progress
	SECURITY_ATTRIBUTES sa = { sizeof( sa ), NULL, TRUE };
	HANDLE readEnd, writeEnd;
	if ( !CreatePipe( &readEnd, &writeEnd, &sa, 0 ) )
		return false;
	SetHandleInformation( readEnd, HANDLE_FLAG_INHERIT, 0 );

	STARTUPINFOA si = {};
	si.cb = sizeof( si );
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = si.hStdError = writeEnd;
	si.hStdInput = GetStdHandle( STD_INPUT_HANDLE );
	PROCESS_INFORMATION pi = {};
	std::vector<char> cmdLine( cmd.begin(), cmd.end() );
	cmdLine.push_back( 0 );
	const BOOL started = CreateProcessA( NULL, cmdLine.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
		NULL, g_game.c_str(), &si, &pi );
	CloseHandle( writeEnd );
	if ( !started ) {
		CloseHandle( readEnd );
		return false;
	}
	g_child = pi.hProcess;

	// progress lines end in \r (they overwrite themselves in a console), others in \n
	std::string line;
	char buf[512];
	DWORD got;
	while ( ReadFile( readEnd, buf, sizeof( buf ), &got, NULL ) && got ) {
		for ( DWORD i = 0; i < got; i++ ) {
			if ( buf[i] == '\r' || buf[i] == '\n' ) {
				if ( !line.empty() ) {
					PostText( WM_BAKE_LINE, 0, line );
					const size_t pc = line.rfind( '%' );
					if ( pc != std::string::npos && pc > 0 ) {
						size_t d = pc;
						while ( d > 0 && line[d - 1] >= '0' && line[d - 1] <= '9' )
							d--;
						if ( d < pc && g_stepsTotal > 0 ) {
							const int pct = std::min( 100, atoi( line.c_str() + d ) );
							PostMessageA( g_wnd, WM_BAKE_PROGRESS, ( g_stepsDone * 1000 + pct * 10 ) / g_stepsTotal, 0 );
						}
					}
				}
				line.clear();
			} else {
				line += buf[i];
			}
		}
	}
	CloseHandle( readEnd );
	WaitForSingleObject( pi.hProcess, INFINITE );
	DWORD code = 1;
	GetExitCodeProcess( pi.hProcess, &code );
	g_child = NULL;
	CloseHandle( pi.hProcess );
	CloseHandle( pi.hThread );
	return code == 0 && !g_cancel && FileExists( out );
}

struct Job {
	int row;
	MapEntry map;
	bool high, low;		// which versions to bake
};
static std::vector<Job> g_jobs;

/*
Every map has two ticks of its own: High spec and Low spec (the list's second and
third column). Click a cell to tick or untick it, or a column's header for the whole
column; All ticks both for every map, None clears all. The ticks say what Bake,
EQ bake and Delete work on.
*/
enum { COL_MAP, COL_HIGH, COL_LOW, COL_SOURCE, COL_STATUS };
static std::vector<char> g_tickHigh, g_tickLow;

static DWORD WINAPI Worker( LPVOID )
{
	const std::string settings = CompilerSettings( ReadConfig( g_game + "\\EternalJK\\eternaljk.cfg" ) );
	g_stepsTotal = 0;
	g_stepsDone = 0;
	for ( const Job &job : g_jobs )
		g_stepsTotal += ( job.high ? 1 : 0 ) + ( job.low ? 1 : 0 );
	PostMessageA( g_wnd, WM_BAKE_PROGRESS, 0, 0 );
	for ( const Job &job : g_jobs ) {
		if ( g_cancel )
			break;
		const bool doHigh = job.high;
		const bool doLow = job.low;
		bool ok = true;
		if ( doHigh && !g_cancel ) {
			PostText( WM_BAKE_ROW, job.row, g_kind == BAKE_EXTREME ? "EQ baking high spec (extreme quality, takes hours)..." : g_kind == BAKE_FAST ? "fast baking high spec (preview)..." : "baking high spec..." );
			ok = BakeOne( job.map, true, settings ) && ok;
			g_stepsDone++;
		}
		if ( doLow && !g_cancel ) {
			PostText( WM_BAKE_ROW, job.row, g_kind == BAKE_EXTREME ? "EQ baking low spec (extreme quality, takes hours)..." : g_kind == BAKE_FAST ? "fast baking low spec (preview)..." : "baking low spec..." );
			ok = BakeOne( job.map, false, settings ) && ok;
			g_stepsDone++;
		}
		PostText( WM_BAKE_ROW, job.row, g_cancel ? "stopped" : ok ? ( job.map.rend2 ? "baked, but the game keeps its rend2 lighting" : StatusOf( job.map ) ) : "FAILED - see the compiler log" );
	}
	PostMessageA( g_wnd, WM_BAKE_DONE, 0, 0 );
	return 0;
}

/*
The texture and shader check. A texture pack added after a map was baked (a
zzz_something.pk3 in base) changes what the map looks like, but not its bake: the
compiler's -check tells, from the bake's list of textures and shaders, without baking.
Runs once in the background when the window opens; at the end it offers to rebake
the maps that changed.
*/
static HANDLE g_checker;
static HANDLE g_checkChild;
static volatile LONG g_checkCancel;
static std::vector<int> g_changed;		// per row: 1 high spec changed, 2 low spec changed

// 0 ok, 2 changed, 3 out of date, 4 missing (see the compiler's -check), -1 failed
static int CheckOne( const MapEntry &m, bool live, const std::string &settings )
{
	std::string cmd = "\"" + g_compiler + "\" -game ja -fs_basepath \"" + g_game + "\" -fs_game EternalJK -devogi"
		+ ( live ? " -live" : "" ) + settings + " -check -out \"" + OutputName( m, live ) + "\" " + m.bsp;
	STARTUPINFOA si = {};
	si.cb = sizeof( si );
	SECURITY_ATTRIBUTES sa = { sizeof( sa ), NULL, TRUE };
	HANDLE nul = CreateFileA( "NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL );
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = si.hStdError = nul;
	si.hStdInput = GetStdHandle( STD_INPUT_HANDLE );
	PROCESS_INFORMATION pi = {};
	std::vector<char> cmdLine( cmd.begin(), cmd.end() );
	cmdLine.push_back( 0 );
	const BOOL started = CreateProcessA( NULL, cmdLine.data(), NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
		NULL, g_game.c_str(), &si, &pi );
	if ( nul != INVALID_HANDLE_VALUE )
		CloseHandle( nul );
	if ( !started )
		return -1;
	g_checkChild = pi.hProcess;
	WaitForSingleObject( pi.hProcess, INFINITE );
	DWORD code = 1;
	GetExitCodeProcess( pi.hProcess, &code );
	g_checkChild = NULL;
	CloseHandle( pi.hProcess );
	CloseHandle( pi.hThread );
	return (int)code;
}

static DWORD WINAPI Checker( LPVOID )
{
	const std::string settings = CompilerSettings( ReadConfig( g_game + "\\EternalJK\\eternaljk.cfg" ) );
	std::vector<int> rows;
	for ( size_t i = 0; i < g_maps.size(); i++ )
		if ( !g_maps[i].rend2 && ( FileExists( OutputName( g_maps[i], true ) ) || FileExists( OutputName( g_maps[i], false ) ) ) )
			rows.push_back( (int)i );
	for ( size_t k = 0; k < rows.size() && !g_checkCancel; k++ ) {
		PostMessageA( g_wnd, WM_CHECK_PROGRESS, k, rows.size() );
		const MapEntry &m = g_maps[rows[k]];
		int changed = 0;
		if ( FileExists( OutputName( m, true ) ) && CheckOne( m, true, settings ) == 2 )
			changed |= 1;
		if ( !g_checkCancel && FileExists( OutputName( m, false ) ) && CheckOne( m, false, settings ) == 2 )
			changed |= 2;
		if ( changed )
			PostMessageA( g_wnd, WM_CHECK_ROW, rows[k], changed );
	}
	PostMessageA( g_wnd, WM_CHECK_DONE, 0, 0 );
	return 0;
}

static void StopChecker()
{
	if ( !g_checker )
		return;
	InterlockedExchange( &g_checkCancel, 1 );
	if ( g_checkChild )
		TerminateProcess( g_checkChild, 1 );
	WaitForSingleObject( g_checker, 5000 );
	CloseHandle( g_checker );
	g_checker = NULL;
}

static void SetBusy( bool busy )
{
	EnableWindow( g_prebake, !busy );
	EnableWindow( g_eqbake, !busy );
	EnableWindow( g_fastbake, !busy );
	EnableWindow( g_delete, !busy );
	EnableWindow( g_all, !busy );
	EnableWindow( g_none, !busy );
	EnableWindow( g_guess, !busy );
	SetWindowTextA( g_exit, busy ? "Stop" : "Exit" );
}

/*
While a bake runs the computer stays awake, like with a video player: no sleep, the
screen stays on. Windows takes it back as soon as the bake ends (or the program does).
*/
static void StayAwake( bool on )
{
	SetThreadExecutionState( on ? ( ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED ) : ES_CONTINUOUS );
}

static void StartPrebake( int kind )
{
	g_jobs.clear();
	for ( size_t i = 0; i < g_maps.size() && i < g_tickHigh.size(); i++ )
		if ( g_tickHigh[i] || g_tickLow[i] )
			g_jobs.push_back( { (int)i, g_maps[i], g_tickHigh[i] != 0, g_tickLow[i] != 0 } );
	if ( g_jobs.empty() ) {
		MessageBoxA( g_wnd, "Tick High spec or Low spec (or both) for the maps you want to bake first.", "Precompile Shaders", MB_OK | MB_ICONINFORMATION );
		return;
	}
	// a fast bake looks very bad and stays until the map is baked again, so nobody should start one by mistake
	if ( kind == BAKE_FAST ) {
		const char *text = "Fast bake is for TESTING ONLY. It looks very bad: blotchy, noisy, blurry light.\n\n"
			"The game keeps using it until you bake the map again with Bake or EQ bake.\n\n"
			"To play, use EQ bake (best, if disk space and time allow it) or Bake (normal quality).\n\n"
			"Fast bake anyway?";
		if ( MessageBoxA( g_wnd, text, "Fast bake - testing only", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 ) != IDYES )
			return;
	}
	if ( kind == BAKE_EXTREME ) {
		std::string list;
		for ( size_t k = 0; k < g_jobs.size() && k < 12; k++ )
			list += "\n" + g_jobs[k].map.bsp + ( g_jobs[k].high && g_jobs[k].low ? "  (high + low)" : g_jobs[k].high ? "  (high)" : "  (low)" );
		if ( g_jobs.size() > 12 )
			list += "\n...";
		const std::string text = "EQ bake: extreme quality, the best light. Recommended whenever disk space and time allow it.\n\n"
			"Four times the rays and the deepest bounces, at resolution scale 12 or more. "
			"The game uses these bakes whatever the player's quality settings.\n\n"
			"It takes hours - a map like ffa5 about 4 on a laptop. The computer stays awake meanwhile.\n" + list + "\n\nStart?";
		if ( MessageBoxA( g_wnd, text.c_str(), "EQ bake", MB_YESNO | MB_ICONQUESTION ) != IDYES )
			return;
	}
	if ( !FileExists( g_compiler ) ) {
		MessageBoxA( g_wnd, "mapcompiler.exe was not found next to this program.\nPut both in the game folder.", "Precompile Shaders", MB_OK | MB_ICONERROR );
		return;
	}
	StopChecker();		// the check and a bake don't run side by side
	g_cancel = 0;
	g_kind = kind;
	StayAwake( true );
	SetBusy( true );
	g_worker = CreateThread( NULL, 0, Worker, NULL, 0, NULL );
}

/*
The list's vertical scrollbar. Windows 11 draws the classic one with its parts in the
wrong order (the slider over the arrow buttons, the arrows over the list's border), so
a Windows 95 scrollbar of our own lies over it and scrolls the list.
*/
static HWND g_sb;
static WNDPROC g_listProc;
enum { SB_PART_NONE, SB_PART_UP, SB_PART_DOWN, SB_PART_PAGEUP, SB_PART_PAGEDOWN, SB_PART_THUMB };
static int g_sbPart;			// the part being pressed
static bool g_sbIn;				// the mouse is still over the pressed part
static int g_sbGrab;			// where the slider was grabbed, pixels from its top
static RECT g_sbRect;			// where the bar was put last, in the window
static SCROLLINFO g_sbInfo;		// what it showed last

struct sbGeom_t {
	int w, h, arrow, top, len;
	SCROLLINFO si;
	bool active;
};

static sbGeom_t SbGeom()
{
	sbGeom_t g = {};
	RECT rc;
	GetClientRect( g_sb, &rc );
	g.w = rc.right;
	g.h = rc.bottom;
	g.arrow = ( std::min )( g.w, g.h / 2 );
	g.si.cbSize = sizeof( g.si );
	g.si.fMask = SIF_ALL;
	GetScrollInfo( g_list, SB_VERT, &g.si );
	const int range = g.si.nMax - g.si.nMin + 1;
	const int track = g.h - 2 * g.arrow;
	g.active = g.si.nPage > 0 && (int)g.si.nPage < range && track >= 8;
	if ( g.active ) {
		g.len = ( std::min )( track, ( std::max )( 8, MulDiv( track, (int)g.si.nPage, range ) ) );
		const int span = range - (int)g.si.nPage;
		g.top = g.arrow + ( span > 0 ? MulDiv( track - g.len, g.si.nPos - g.si.nMin, span ) : 0 );
	}
	return g;
}

static int SbPartAt( const sbGeom_t &g, int y )
{
	if ( y < g.arrow ) return SB_PART_UP;
	if ( y >= g.h - g.arrow ) return SB_PART_DOWN;
	if ( !g.active ) return SB_PART_NONE;
	if ( y < g.top ) return SB_PART_PAGEUP;
	if ( y >= g.top + g.len ) return SB_PART_PAGEDOWN;
	return SB_PART_THUMB;
}

// scrolls the list so its top row is 'pos'
static void SbScrollTo( int pos )
{
	SCROLLINFO si = { sizeof( si ), SIF_ALL };
	GetScrollInfo( g_list, SB_VERT, &si );
	pos = ( std::max )( si.nMin, ( std::min )( pos, si.nMax - (int)si.nPage + 1 ) );
	if ( pos == si.nPos )
		return;
	RECT ir = {};
	int rowH = 16;
	if ( ListView_GetItemRect( g_list, 0, &ir, LVIR_BOUNDS ) && ir.bottom > ir.top )
		rowH = ir.bottom - ir.top;
	ListView_Scroll( g_list, 0, ( pos - si.nPos ) * rowH );
}

static void SbStep()
{
	const sbGeom_t g = SbGeom();
	if ( !g_sbIn )
		return;
	switch ( g_sbPart ) {
	case SB_PART_UP: SbScrollTo( g.si.nPos - 1 ); break;
	case SB_PART_DOWN: SbScrollTo( g.si.nPos + 1 ); break;
	case SB_PART_PAGEUP: SbScrollTo( g.si.nPos - ( std::max )( 1, (int)g.si.nPage ) ); break;
	case SB_PART_PAGEDOWN: SbScrollTo( g.si.nPos + ( std::max )( 1, (int)g.si.nPage ) ); break;
	}
}

// the list's sunken border: Windows draws the arrows of its own scrollbar over it
static void ListBorder()
{
	RECT r;
	GetWindowRect( g_list, &r );
	OffsetRect( &r, -r.left, -r.top );
	HDC dc = GetWindowDC( g_list );
	DrawEdge( dc, &r, EDGE_SUNKEN, BF_RECT );
	ReleaseDC( g_list, dc );
}

// follows the list's own scrollbar: where it is, whether it is shown, where it stands
static void SbSync()
{
	if ( !g_sb || !g_list )
		return;
	SCROLLBARINFO sbi = { sizeof( sbi ) };
	const bool shown = GetScrollBarInfo( g_list, OBJID_VSCROLL, &sbi ) && !( sbi.rgstate[0] & ( STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN ) )
		&& sbi.rcScrollBar.right > sbi.rcScrollBar.left;
	if ( !shown ) {
		if ( IsWindowVisible( g_sb ) )
			ShowWindow( g_sb, SW_HIDE );
		return;
	}
	RECT r = sbi.rcScrollBar;
	MapWindowPoints( NULL, GetParent( g_sb ), (POINT *)&r, 2 );
	if ( !EqualRect( &r, &g_sbRect ) || !IsWindowVisible( g_sb ) ) {
		g_sbRect = r;
		SetWindowPos( g_sb, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW );
		InvalidateRect( g_sb, NULL, FALSE );
	}
	SCROLLINFO si = { sizeof( si ), SIF_ALL };
	GetScrollInfo( g_list, SB_VERT, &si );
	if ( si.nMin != g_sbInfo.nMin || si.nMax != g_sbInfo.nMax || si.nPage != g_sbInfo.nPage || si.nPos != g_sbInfo.nPos ) {
		g_sbInfo = si;
		InvalidateRect( g_sb, NULL, FALSE );
		ListBorder();		// Windows has just drawn its scrollbar again
	}
}

static LRESULT CALLBACK ListProc( HWND wnd, UINT msg, WPARAM wp, LPARAM lp )
{
	const LRESULT r = CallWindowProcA( g_listProc, wnd, msg, wp, lp );
	if ( msg == WM_NCPAINT )
		ListBorder();
	static bool inside;
	if ( !inside && msg != WM_NCDESTROY ) {
		inside = true;
		SbSync();
		inside = false;
	}
	return r;
}

static void SbArrow( HDC dc, const RECT &b, bool up, bool pressed, bool enabled )
{
	const int n = ( std::max )( 2, (int)( b.right - b.left ) / 4 );		// rows: 1, 3, 5, 7 wide at 17 pixels
	const int cx = ( b.left + b.right ) / 2 + ( pressed ? 1 : 0 );
	const int top = ( b.top + b.bottom - n ) / 2 + ( pressed ? 1 : 0 );
	auto draw = [&]( int dx, int dy, int colour ) {
		for ( int i = 0; i < n; i++ ) {
			const int row = up ? i : n - 1 - i;
			RECT l = { cx - i + dx, top + row + dy, cx + i + 1 + dx, top + row + 1 + dy };
			FillRect( dc, &l, GetSysColorBrush( colour ) );
		}
	};
	if ( enabled )
		draw( 0, 0, COLOR_BTNTEXT );
	else {
		draw( 1, 1, COLOR_BTNHIGHLIGHT );		// greyed, engraved like Windows 95
		draw( 0, 0, COLOR_BTNSHADOW );
	}
}

static void SbButton( HDC dc, RECT b, bool up, bool pressed, bool enabled )
{
	FillRect( dc, &b, GetSysColorBrush( COLOR_BTNFACE ) );
	if ( pressed )
		FrameRect( dc, &b, GetSysColorBrush( COLOR_BTNSHADOW ) );
	else
		DrawEdge( dc, &b, EDGE_RAISED, BF_RECT );
	SbArrow( dc, b, up, pressed, enabled );
}

static void SbPaint( HWND wnd )
{
	PAINTSTRUCT ps;
	HDC wdc = BeginPaint( wnd, &ps );
	const sbGeom_t g = SbGeom();
	HDC dc = CreateCompatibleDC( wdc );
	HBITMAP bmp = CreateCompatibleBitmap( wdc, ( std::max )( 1, g.w ), ( std::max )( 1, g.h ) );
	HGDIOBJ old = SelectObject( dc, bmp );

	// the track: the checkered grey and white of Windows 95, black and grey where pressed
	static const WORD dots[8] = { 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa };
	HBITMAP pat = CreateBitmap( 8, 8, 1, 1, dots );
	HBRUSH checker = CreatePatternBrush( pat );
	auto track = [&]( int y0, int y1, bool pressed ) {
		if ( y1 <= y0 )
			return;
		RECT t = { 0, y0, g.w, y1 };
		SetTextColor( dc, GetSysColor( pressed ? COLOR_3DDKSHADOW : COLOR_BTNFACE ) );
		SetBkColor( dc, GetSysColor( pressed ? COLOR_BTNSHADOW : COLOR_BTNHIGHLIGHT ) );
		FillRect( dc, &t, checker );
	};
	const bool down = GetCapture() == wnd && g_sbIn;
	if ( g.active ) {
		track( g.arrow, g.top, down && g_sbPart == SB_PART_PAGEUP );
		track( g.top + g.len, g.h - g.arrow, down && g_sbPart == SB_PART_PAGEDOWN );
		RECT th = { 0, g.top, g.w, g.top + g.len };
		FillRect( dc, &th, GetSysColorBrush( COLOR_BTNFACE ) );
		DrawEdge( dc, &th, EDGE_RAISED, BF_RECT );
	} else
		track( g.arrow, g.h - g.arrow, false );
	SbButton( dc, { 0, 0, g.w, g.arrow }, true, down && g_sbPart == SB_PART_UP, g.active );
	SbButton( dc, { 0, g.h - g.arrow, g.w, g.h }, false, down && g_sbPart == SB_PART_DOWN, g.active );

	BitBlt( wdc, 0, 0, g.w, g.h, dc, 0, 0, SRCCOPY );
	SelectObject( dc, old );
	DeleteObject( bmp );
	DeleteDC( dc );
	DeleteObject( checker );
	DeleteObject( pat );
	EndPaint( wnd, &ps );
}

static LRESULT CALLBACK SbProc( HWND wnd, UINT msg, WPARAM wp, LPARAM lp )
{
	switch ( msg ) {
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
		SbPaint( wnd );
		return 0;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		const sbGeom_t g = SbGeom();
		const int y = (short)HIWORD( lp );
		g_sbPart = SbPartAt( g, y );
		if ( g_sbPart == SB_PART_NONE || ( !g.active && g_sbPart != SB_PART_THUMB ) ) {
			g_sbPart = SB_PART_NONE;
			return 0;
		}
		SetCapture( wnd );
		g_sbIn = true;
		if ( g_sbPart == SB_PART_THUMB )
			g_sbGrab = y - g.top;
		else {
			SbStep();
			SetTimer( wnd, 1, 350, NULL );		// held down: repeats, after a moment
		}
		InvalidateRect( wnd, NULL, FALSE );
		return 0;
	}
	case WM_MOUSEMOVE: {
		if ( GetCapture() != wnd )
			return 0;
		const sbGeom_t g = SbGeom();
		const int y = (short)HIWORD( lp );
		if ( g_sbPart == SB_PART_THUMB && g.active ) {
			const int range = g.si.nMax - g.si.nMin + 1 - (int)g.si.nPage;
			const int room = g.h - 2 * g.arrow - g.len;
			const int top = ( std::max )( 0, ( std::min )( room, y - g_sbGrab - g.arrow ) );
			if ( room > 0 )
				SbScrollTo( g.si.nMin + ( top * range + room / 2 ) / room );
		} else {
			bool in;
			if ( g_sbPart == SB_PART_PAGEUP || g_sbPart == SB_PART_PAGEDOWN ) {
				const int x = (short)LOWORD( lp );
				in = x >= -20 && x < g.w + 20 && y >= g.arrow && y < g.h - g.arrow;
			} else
				in = SbPartAt( g, y ) == g_sbPart;
			if ( in != g_sbIn ) {
				g_sbIn = in;
				InvalidateRect( wnd, NULL, FALSE );
			}
		}
		return 0;
	}
	case WM_TIMER: {
		SetTimer( wnd, 1, 50, NULL );
		POINT p;
		GetCursorPos( &p );
		ScreenToClient( wnd, &p );
		const sbGeom_t g = SbGeom();
		// a page step stops once the slider reaches the mouse
		if ( ( g_sbPart == SB_PART_PAGEUP && p.y >= g.top ) || ( g_sbPart == SB_PART_PAGEDOWN && p.y < g.top + g.len ) )
			return 0;
		SbStep();
		InvalidateRect( wnd, NULL, FALSE );
		return 0;
	}
	case WM_LBUTTONUP:
		if ( GetCapture() == wnd )
			ReleaseCapture();
		return 0;
	case WM_CAPTURECHANGED:
		KillTimer( wnd, 1 );
		g_sbPart = SB_PART_NONE;
		g_sbIn = false;
		InvalidateRect( wnd, NULL, FALSE );
		return 0;
	case WM_MOUSEWHEEL:
		return SendMessageA( g_list, msg, wp, lp );
	}
	return DefWindowProcA( wnd, msg, wp, lp );
}

static void Layout( int w, int h )
{
	MoveWindow( g_list, 10, 10, w - 20, h - 114, TRUE );
	MoveWindow( g_status, 10, h - 96, w - 20, 20, TRUE );
	MoveWindow( g_progress, 10, h - 72, w - 20, 18, TRUE );
	MoveWindow( g_all, 10, h - 44, 80, 30, TRUE );
	MoveWindow( g_none, 95, h - 44, 80, 30, TRUE );
	MoveWindow( g_guess, 185, h - 44, ( std::max )( 60, w - 630 - 195 ), 30, TRUE );
	MoveWindow( g_settings, w - 630, h - 44, 95, 30, TRUE );
	MoveWindow( g_delete, w - 525, h - 44, 95, 30, TRUE );
	MoveWindow( g_fastbake, w - 420, h - 44, 95, 30, TRUE );
	MoveWindow( g_eqbake, w - 315, h - 44, 95, 30, TRUE );
	MoveWindow( g_prebake, w - 210, h - 44, 95, 30, TRUE );
	MoveWindow( g_exit, w - 105, h - 44, 95, 30, TRUE );

	// the last column ("Baked") takes the rest of the list's width, so the columns always
	// fit: no sideways scrollbar, and no empty square where it met the vertical one
	if ( g_list ) {
		RECT rc;
		GetClientRect( g_list, &rc );
		int used = 0;
		for ( int c = 0; c < COL_STATUS; c++ )
			used += ListView_GetColumnWidth( g_list, c );
		ListView_SetColumnWidth( g_list, COL_STATUS, ( std::max )( 120, (int)( rc.right - rc.left ) - used ) );
		SbSync();
	}
}

/*
Delete: the ticked bakes (High spec ticked: the high spec file, Low spec: the low
spec file) go to the Recycle Bin, after asking.
*/
static void ShowTicks( int row );
static void DeleteTicked()
{
	std::vector<std::string> files;
	std::vector<std::pair<int, bool>> which;		// row, high spec
	for ( size_t i = 0; i < g_maps.size() && i < g_tickHigh.size(); i++ )
		for ( int live = 1; live >= 0; live-- )
			if ( ( live ? g_tickHigh[i] : g_tickLow[i] ) && FileExists( OutputName( g_maps[i], live != 0 ) ) ) {
				files.push_back( OutputName( g_maps[i], live != 0 ) );
				which.push_back( { (int)i, live != 0 } );
			}
	if ( files.empty() ) {
		MessageBoxA( g_wnd, "None of the ticked maps has a bake to delete.@B@nTick High spec or Low spec for the bakes you want to delete.", "Precompile Shaders", MB_OK | MB_ICONINFORMATION );
		return;
	}
	std::string text = "Delete these bakes? They go to the Recycle Bin.@B@n";
	for ( size_t k = 0; k < which.size() && k < 15; k++ )
		text += "@B@n" + g_maps[which[k].first].bsp + ( which[k].second ? "  - high spec" : "  - low spec" );
	if ( which.size() > 15 )
		text += "@B@n...";
	if ( MessageBoxA( g_wnd, text.c_str(), "Delete", MB_YESNO | MB_ICONQUESTION ) != IDYES )
		return;
	std::vector<char> from;
	for ( const std::string &f : files ) {
		from.insert( from.end(), f.begin(), f.end() );
		from.push_back( 0 );
	}
	from.push_back( 0 );		// the list of files ends with two zeros
	SHFILEOPSTRUCTA op = {};
	op.hwnd = g_wnd;
	op.wFunc = FO_DELETE;
	op.pFrom = from.data();
	op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
	SHFileOperationA( &op );
	std::string failed;
	for ( size_t k = 0; k < which.size(); k++ ) {
		const int row = which[k].first;
		const bool live = which[k].second;
		if ( FileExists( files[k] ) ) {
			failed += "@B@n" + files[k];
			continue;
		}
		if ( (size_t)row < g_changed.size() )
			g_changed[row] &= live ? ~1 : ~2;
		if ( live )
			g_tickHigh[row] = 0;
		else
			g_tickLow[row] = 0;
		ShowTicks( row );
		SetRow( row, COL_STATUS, StatusOf( g_maps[row] ) );
	}
	if ( !failed.empty() )
		MessageBoxA( g_wnd, ( "Could not delete (is the game using it right now?):" + failed ).c_str(), "Precompile Shaders", MB_OK | MB_ICONERROR );
}

// a map's two tick cells
static void ShowTicks( int row )
{
	SetRow( row, COL_HIGH, g_tickHigh[row] ? "[X]" : "[  ]" );
	SetRow( row, COL_LOW, g_tickLow[row] ? "[X]" : "[  ]" );
}

static void SetTicks( int row, bool high, bool low )
{
	if ( row < 0 || (size_t)row >= g_tickHigh.size() )
		return;
	g_tickHigh[row] = high;
	g_tickLow[row] = low;
	ShowTicks( row );
}

static void FillList()
{
	ListView_DeleteAllItems( g_list );
	g_tickHigh.assign( g_maps.size(), 0 );
	g_tickLow.assign( g_maps.size(), 0 );
	for ( size_t i = 0; i < g_maps.size(); i++ ) {
		LVITEMA it = {};
		it.mask = LVIF_TEXT;
		it.iItem = (int)i;
		it.pszText = (LPSTR)g_maps[i].bsp.c_str();
		ListView_InsertItem( g_list, &it );
		ShowTicks( (int)i );
		SetRow( (int)i, COL_SOURCE, g_maps[i].source );
		SetRow( (int)i, COL_STATUS, StatusOf( g_maps[i] ) );
	}
	char text[256];
	snprintf( text, sizeof( text ), "%d maps found. Baked files go to %s\\EternalJK\\maps", (int)g_maps.size(), g_game.c_str() );
	SetWindowTextA( g_status, text );
}

/*
===========================================================================
The Windows 95 look

The window has no frame from Windows: it draws its own, the way Windows 95 did - a
raised grey 3D border and a navy title bar (grey when the window is not active) with
the icon, the title in bold and the three caption buttons. The frame is the
"non-client" area: WM_NCCALCSIZE makes room for it, WM_NCPAINT draws it,
WM_NCHITTEST tells Windows where the title bar, the borders and the buttons are,
so moving and resizing work as usual.
===========================================================================
*/
enum { K_BORDER = 4, K_CAPTION = 18, K_BTN_W = 16, K_BTN_H = 14 };
enum { HIT_NONE = 0 };
static bool g_active = true;
static int g_pressedBtn;		// HTCLOSE / HTMAXBUTTON / HTMINBUTTON while held down
static HFONT g_font95, g_fontTitle;
static HICON g_smallIcon;

// the caption buttons, in window coordinates
static RECT CaptionButton( HWND wnd, int which )
{
	RECT w;
	GetWindowRect( wnd, &w );
	const int width = w.right - w.left;
	const int top = K_BORDER + ( K_CAPTION - K_BTN_H ) / 2;
	int right = width - K_BORDER - 2;
	if ( which == HTMAXBUTTON )
		right -= K_BTN_W + 2;
	else if ( which == HTMINBUTTON )
		right -= K_BTN_W * 2 + 2;
	RECT r = { right - K_BTN_W, top, right, top + K_BTN_H };
	return r;
}

// (a dialog - the sleep countdown - has only the close button)
static void PaintFrame95Ex( HWND wnd, bool active, int pressed, bool dialog )
{
	HDC dc = GetWindowDC( wnd );
	RECT w;
	GetWindowRect( wnd, &w );
	RECT r = { 0, 0, w.right - w.left, w.bottom - w.top };

	// the border: raised 3D edge, then grey up to the client area
	HBRUSH face = GetSysColorBrush( COLOR_BTNFACE );
	RECT band;
	band = { 0, 0, r.right, K_BORDER + K_CAPTION + 1 }; FillRect( dc, &band, face );
	band = { 0, r.bottom - K_BORDER, r.right, r.bottom }; FillRect( dc, &band, face );
	band = { 0, 0, K_BORDER, r.bottom }; FillRect( dc, &band, face );
	band = { r.right - K_BORDER, 0, r.right, r.bottom }; FillRect( dc, &band, face );
	DrawEdge( dc, &r, EDGE_RAISED, BF_RECT );

	// the title bar
	RECT cap = { K_BORDER, K_BORDER, r.right - K_BORDER, K_BORDER + K_CAPTION };
	HBRUSH bar = CreateSolidBrush( active ? RGB( 0, 0, 128 ) : RGB( 128, 128, 128 ) );
	FillRect( dc, &cap, bar );
	DeleteObject( bar );
	if ( g_smallIcon )
		DrawIconEx( dc, cap.left + 1, cap.top + 1, g_smallIcon, 16, 16, 0, NULL, DI_NORMAL );
	char title[256];
	GetWindowTextA( wnd, title, sizeof( title ) );
	RECT text = { cap.left + 20, cap.top, CaptionButton( wnd, dialog ? HTCLOSE : HTMINBUTTON ).left - 4, cap.bottom };
	SetBkMode( dc, TRANSPARENT );
	SetTextColor( dc, active ? RGB( 255, 255, 255 ) : RGB( 192, 192, 192 ) );
	HGDIOBJ old = SelectObject( dc, g_fontTitle );
	DrawTextA( dc, title, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX );
	SelectObject( dc, old );

	// the caption buttons
	RECT b;
	if ( !dialog ) {
		b = CaptionButton( wnd, HTMINBUTTON );
		DrawFrameControl( dc, &b, DFC_CAPTION, DFCS_CAPTIONMIN | ( pressed == HTMINBUTTON ? DFCS_PUSHED : 0 ) );
		b = CaptionButton( wnd, HTMAXBUTTON );
		DrawFrameControl( dc, &b, DFC_CAPTION, ( IsZoomed( wnd ) ? DFCS_CAPTIONRESTORE : DFCS_CAPTIONMAX ) | ( pressed == HTMAXBUTTON ? DFCS_PUSHED : 0 ) );
	}
	b = CaptionButton( wnd, HTCLOSE );
	DrawFrameControl( dc, &b, DFC_CAPTION, DFCS_CAPTIONCLOSE | ( pressed == HTCLOSE ? DFCS_PUSHED : 0 ) );
	ReleaseDC( wnd, dc );
}

static void PaintFrame95( HWND wnd )
{
	PaintFrame95Ex( wnd, g_active, g_pressedBtn, false );
}

static LRESULT HitTest95( HWND wnd, LPARAM lp )
{
	RECT w;
	GetWindowRect( wnd, &w );
	POINT pt = { (short)LOWORD( lp ) - w.left, (short)HIWORD( lp ) - w.top };
	const int width = w.right - w.left, height = w.bottom - w.top;
	for ( int which : { HTCLOSE, HTMAXBUTTON, HTMINBUTTON } ) {
		RECT b = CaptionButton( wnd, which );
		if ( PtInRect( &b, pt ) )
			return which;
	}
	if ( !IsZoomed( wnd ) ) {
		const int g = K_BORDER + 2;	// a little more grip than the border is wide
		const bool left = pt.x < g, right = pt.x >= width - g, top = pt.y < g, bottom = pt.y >= height - g;
		if ( top && left ) return HTTOPLEFT;
		if ( top && right ) return HTTOPRIGHT;
		if ( bottom && left ) return HTBOTTOMLEFT;
		if ( bottom && right ) return HTBOTTOMRIGHT;
		if ( left ) return HTLEFT;
		if ( right ) return HTRIGHT;
		if ( top ) return HTTOP;
		if ( bottom ) return HTBOTTOM;
	}
	if ( pt.y < K_BORDER + K_CAPTION ) {
		if ( pt.x < K_BORDER + 18 )
			return HTSYSMENU;
		return HTCAPTION;
	}
	return HTCLIENT;
}

/*
===========================================================================
Sleep after the bake

A small Windows 95 style window: the bake is done, the computer goes to sleep in 30
seconds. Cancel (also Esc, Enter or the close button) keeps it awake; Sleep now
doesn't wait. It stays on top of everything, so it is seen even with the main
window in the tray.
===========================================================================
*/
static HWND g_sleepWnd, g_sleepText, g_sleepCount;
static int g_sleepLeft;
static bool g_sleepActive = true;
static int g_sleepPressed;

// puts the computer to sleep (the process needs the shutdown privilege for that)
static void SleepNow()
{
	HANDLE token;
	if ( OpenProcessToken( GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token ) ) {
		TOKEN_PRIVILEGES tp = {};
		tp.PrivilegeCount = 1;
		tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
		if ( LookupPrivilegeValueA( NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid ) )
			AdjustTokenPrivileges( token, FALSE, &tp, 0, NULL, NULL );
		CloseHandle( token );
	}
	// (sleep, not hibernate; wake-up events stay allowed)
	SetSuspendState( FALSE, FALSE, FALSE );
}

static void UpdateSleepCount()
{
	char text[128];
	snprintf( text, sizeof( text ), "Going to sleep in %d second%s...", g_sleepLeft, g_sleepLeft == 1 ? "" : "s" );
	SetWindowTextA( g_sleepCount, text );
}

// closes the window; sleep = go to sleep now, otherwise it was cancelled
static void EndSleepPopup( bool sleep )
{
	if ( !g_sleepWnd )
		return;
	KillTimer( g_sleepWnd, 1 );
	DestroyWindow( g_sleepWnd );
	g_sleepWnd = NULL;
	if ( sleep ) {
		SetWindowTextA( g_status, "Done. The computer went to sleep after the bake." );
		SleepNow();
	} else {
		SetWindowTextA( g_status, "Done. Going to sleep was cancelled." );
	}
}

static LRESULT CALLBACK SleepProc( HWND wnd, UINT msg, WPARAM wp, LPARAM lp )
{
	switch ( msg ) {
	case WM_NCCALCSIZE: {
		RECT *r = wp ? &( (NCCALCSIZE_PARAMS *)lp )->rgrc[0] : (RECT *)lp;
		r->left += K_BORDER;
		r->right -= K_BORDER;
		r->top += K_BORDER + K_CAPTION + 1;
		r->bottom -= K_BORDER;
		return 0;
	}
	case WM_NCPAINT:
		PaintFrame95Ex( wnd, g_sleepActive, g_sleepPressed, true );
		return 0;
	case WM_NCACTIVATE:
		g_sleepActive = wp != 0;
		PaintFrame95Ex( wnd, g_sleepActive, g_sleepPressed, true );
		return TRUE;
	case WM_NCHITTEST: {
		RECT w;
		GetWindowRect( wnd, &w );
		POINT pt = { (short)LOWORD( lp ) - w.left, (short)HIWORD( lp ) - w.top };
		RECT b = CaptionButton( wnd, HTCLOSE );
		if ( PtInRect( &b, pt ) )
			return HTCLOSE;
		if ( pt.y < K_BORDER + K_CAPTION )
			return HTCAPTION;		// (no resizing: it is a dialog)
		return HTCLIENT;
	}
	case WM_NCLBUTTONDOWN:
		if ( wp == HTCLOSE ) {
			g_sleepPressed = HTCLOSE;
			PaintFrame95Ex( wnd, g_sleepActive, g_sleepPressed, true );
			return 0;
		}
		break;
	case WM_NCMOUSELEAVE:
	case WM_NCLBUTTONUP:
		if ( g_sleepPressed ) {
			g_sleepPressed = 0;
			PaintFrame95Ex( wnd, g_sleepActive, 0, true );
			if ( msg == WM_NCLBUTTONUP && wp == HTCLOSE )
				EndSleepPopup( false );
			return 0;
		}
		break;
	case WM_NCRBUTTONUP:
	case WM_NCLBUTTONDBLCLK:
		return 0;		// no system menu, no maximising
	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint( wnd, &ps );
		DrawIconEx( dc, 14, 14, LoadIcon( NULL, IDI_WARNING ), 32, 32, 0, NULL, DI_NORMAL );
		EndPaint( wnd, &ps );
		return 0;
	}
	case WM_TIMER:
		if ( --g_sleepLeft <= 0 )
			EndSleepPopup( true );
		else
			UpdateSleepCount();
		return 0;
	case WM_COMMAND:
		if ( LOWORD( wp ) == ID_SLEEP_NOW )
			EndSleepPopup( true );
		else if ( LOWORD( wp ) == IDCANCEL || LOWORD( wp ) == IDOK )
			EndSleepPopup( false );		// (Enter presses the default button: Cancel)
		return 0;
	case WM_CLOSE:
		EndSleepPopup( false );
		return 0;
	}
	return DefWindowProcA( wnd, msg, wp, lp );
}

static void ShowSleepPopup()
{
	if ( g_sleepWnd )
		return;
	static bool registered;
	HINSTANCE inst = GetModuleHandleA( NULL );
	if ( !registered ) {
		WNDCLASSA wc = {};
		wc.lpfnWndProc = SleepProc;
		wc.hInstance = inst;
		wc.hCursor = LoadCursor( NULL, IDC_ARROW );
		wc.hbrBackground = (HBRUSH)( COLOR_BTNFACE + 1 );
		wc.lpszClassName = "DevoPrecompileSleep";
		RegisterClassA( &wc );
		registered = true;
	}
	// client 340 x 112, plus the Windows 95 frame
	const int w = 340 + K_BORDER * 2, h = 112 + K_BORDER * 2 + K_CAPTION + 1;
	g_sleepWnd = CreateWindowExA( WS_EX_TOPMOST | WS_EX_CONTROLPARENT, "DevoPrecompileSleep", "Precompile Shaders",
		WS_POPUP | WS_CLIPCHILDREN, ( GetSystemMetrics( SM_CXSCREEN ) - w ) / 2, ( GetSystemMetrics( SM_CYSCREEN ) - h ) / 2,
		w, h, NULL, NULL, inst, NULL );
	auto make = [&]( const char *cls, const char *text, DWORD style, int id, int x, int y, int cw, int ch ) {
		HWND c = CreateWindowExA( 0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, cw, ch, g_sleepWnd, (HMENU)(INT_PTR)id, inst, NULL );
		SendMessageA( c, WM_SETFONT, (WPARAM)g_font95, TRUE );
		SetWindowTheme( c, L"", L"" );		// classic, whatever the system theme
		return c;
	};
	g_sleepText = make( "STATIC", "The bake is finished. The computer will go to sleep in 30 seconds. Press Cancel to keep it awake.",
		SS_LEFT, -1, 60, 14, 268, 40 );
	g_sleepCount = make( "STATIC", "", SS_LEFT, -1, 60, 54, 268, 16 );
	make( "BUTTON", "Sleep now", BS_PUSHBUTTON | WS_TABSTOP, ID_SLEEP_NOW, 92, 80, 75, 23 );
	HWND cancel = make( "BUTTON", "Cancel", BS_DEFPUSHBUTTON | WS_TABSTOP, IDCANCEL, 175, 80, 75, 23 );
	g_sleepLeft = 30;
	UpdateSleepCount();
	ShowWindow( g_sleepWnd, SW_SHOW );
	SetForegroundWindow( g_sleepWnd );
	SetFocus( cancel );
	SetTimer( g_sleepWnd, 1, 1000, NULL );
	MessageBeep( MB_ICONWARNING );
}

static LRESULT CALLBACK WndProc( HWND wnd, UINT msg, WPARAM wp, LPARAM lp )
{
	switch ( msg ) {
	// ---- the Windows 95 frame ----
	case WM_NCCALCSIZE: {
		RECT *r = wp ? &( (NCCALCSIZE_PARAMS *)lp )->rgrc[0] : (RECT *)lp;
		r->left += K_BORDER;
		r->right -= K_BORDER;
		r->top += K_BORDER + K_CAPTION + 1;
		r->bottom -= K_BORDER;
		return 0;
	}
	case WM_NCPAINT:
		PaintFrame95( wnd );
		return 0;
	case WM_NCACTIVATE:
		g_active = wp != 0;
		PaintFrame95( wnd );
		return TRUE;
	case WM_SETTEXT: {
		const LRESULT res = DefWindowProcA( wnd, msg, wp, lp );
		PaintFrame95( wnd );
		return res;
	}
	case WM_NCHITTEST:
		return HitTest95( wnd, lp );
	case WM_NCLBUTTONDOWN:
		if ( wp == HTCLOSE || wp == HTMAXBUTTON || wp == HTMINBUTTON ) {
			g_pressedBtn = (int)wp;
			PaintFrame95( wnd );
			return 0;
		}
		if ( wp == HTSYSMENU )
			return 0;
		break;
	case WM_NCLBUTTONDBLCLK:
		if ( wp == HTSYSMENU ) {
			PostMessageA( wnd, WM_CLOSE, 0, 0 );
			return 0;
		}
		if ( wp == HTCAPTION ) {
			ShowWindow( wnd, IsZoomed( wnd ) ? SW_RESTORE : SW_MAXIMIZE );
			return 0;
		}
		break;
	case WM_NCMOUSELEAVE:
	case WM_NCLBUTTONUP: {
		const int pressed = g_pressedBtn;
		g_pressedBtn = 0;
		if ( pressed ) {
			PaintFrame95( wnd );
			if ( msg == WM_NCLBUTTONUP && (int)wp == pressed ) {
				if ( pressed == HTCLOSE )
					PostMessageA( wnd, WM_CLOSE, 0, 0 );
				else if ( pressed == HTMAXBUTTON )
					ShowWindow( wnd, IsZoomed( wnd ) ? SW_RESTORE : SW_MAXIMIZE );
				else
					ShowWindow( wnd, SW_MINIMIZE );
			}
			return 0;
		}
		break;
	}
	case WM_NCRBUTTONUP:
		if ( wp == HTCAPTION || wp == HTSYSMENU ) {
			HMENU sys = GetSystemMenu( wnd, FALSE );
			const int pick = TrackPopupMenu( sys, TPM_RETURNCMD, (short)LOWORD( lp ), (short)HIWORD( lp ), 0, wnd, NULL );
			if ( pick )
				SendMessageA( wnd, WM_SYSCOMMAND, pick, 0 );
			return 0;
		}
		break;
	case WM_NCMOUSEMOVE:
		if ( g_pressedBtn && (int)wp != g_pressedBtn ) {
			g_pressedBtn = 0;
			PaintFrame95( wnd );
		}
		break;

	case WM_CREATE: {
		// MS Sans Serif 8, the Windows 95 font, and its bold version for the title bar
		HDC sdc = GetDC( NULL );
		const int px = -MulDiv( 8, GetDeviceCaps( sdc, LOGPIXELSY ), 72 );
		ReleaseDC( NULL, sdc );
		g_font95 = CreateFontA( px, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "MS Sans Serif" );
		g_fontTitle = CreateFontA( px, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, "MS Sans Serif" );
		g_smallIcon = (HICON)LoadImageA( GetModuleHandleA( NULL ), MAKEINTRESOURCEA( 1 ), IMAGE_ICON, 16, 16, 0 );
		HFONT font = g_font95;
		auto make = [&]( const char *cls, const char *text, DWORD style, int id, DWORD exStyle = 0 ) {
			HWND h = CreateWindowExA( exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, wnd, (HMENU)(INT_PTR)id, NULL, NULL );
			SendMessageA( h, WM_SETFONT, (WPARAM)font, TRUE );
			SetWindowTheme( h, L"", L"" );		// classic, whatever the system theme
			return h;
		};
		g_list = make( WC_LISTVIEWA, "", LVS_REPORT | LVS_SHOWSELALWAYS | WS_CLIPSIBLINGS, ID_LIST, WS_EX_CLIENTEDGE );
		SetWindowTheme( ListView_GetHeader( g_list ), L"", L"" );
		{
			// our Windows 95 scrollbar, over the list's own
			WNDCLASSA sc = {};
			sc.lpfnWndProc = SbProc;
			sc.style = CS_DBLCLKS;
			sc.hInstance = GetModuleHandleA( NULL );
			sc.hCursor = LoadCursor( NULL, IDC_ARROW );
			sc.lpszClassName = "DevoScroll95";
			RegisterClassA( &sc );
			g_sb = CreateWindowExA( 0, sc.lpszClassName, "", WS_CHILD, 0, 0, 10, 10, wnd, NULL, sc.hInstance, NULL );
			g_listProc = (WNDPROC)SetWindowLongPtrA( g_list, GWLP_WNDPROC, (LONG_PTR)ListProc );
		}
		ListView_SetExtendedListViewStyle( g_list, LVS_EX_FULLROWSELECT );
		const char *cols[] = { "Map", "High spec", "Low spec", "Found in", "Baked" };
		const int widths[] = { 220, 70, 70, 140, 420 };
		for ( int i = 0; i < 5; i++ ) {
			LVCOLUMNA c = {};
			c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
			c.fmt = ( i == COL_HIGH || i == COL_LOW ) ? LVCFMT_CENTER : LVCFMT_LEFT;
			c.pszText = (LPSTR)cols[i];
			c.cx = widths[i];
			ListView_InsertColumn( g_list, i, &c );
		}
		g_status = make( "STATIC", "", SS_LEFTNOWORDWRAP, ID_STATUS );
		g_progress = make( PROGRESS_CLASSA, "", 0, ID_PROGRESS, WS_EX_STATICEDGE );		// blocks, like Windows 95
		SendMessageA( g_progress, PBM_SETRANGE32, 0, 1000 );
		g_all = make( "BUTTON", "All", BS_PUSHBUTTON, ID_ALL );
		g_none = make( "BUTTON", "None", BS_PUSHBUTTON, ID_NONE );
		g_guess = make( "BUTTON", "Guess missing lights", BS_AUTOCHECKBOX, ID_GUESS );
		g_settings = make( "BUTTON", "Settings", BS_PUSHBUTTON, ID_SETTINGS );
		g_delete = make( "BUTTON", "Delete", BS_PUSHBUTTON, ID_DELETE );
		g_fastbake = make( "BUTTON", "Fast bake", BS_PUSHBUTTON, ID_FASTBAKE );
		g_eqbake = make( "BUTTON", "EQ bake", BS_PUSHBUTTON, ID_EQBAKE );
		g_prebake = make( "BUTTON", "Bake", BS_DEFPUSHBUTTON, ID_PREBAKE );
		g_exit = make( "BUTTON", "Exit", BS_PUSHBUTTON, ID_EXIT );

		// the yellow hover tips of Windows 95: after a moment over a button or box
		g_tips = CreateWindowExA( WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
			CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, wnd, NULL, NULL, NULL );
		SetWindowTheme( g_tips, L"", L"" );
		SendMessageA( g_tips, WM_SETFONT, (WPARAM)font, TRUE );
		SendMessageA( g_tips, TTM_SETMAXTIPWIDTH, 0, 340 );
		SendMessageA( g_tips, TTM_SETTIPBKCOLOR, RGB( 255, 255, 225 ), 0 );	// the pale yellow of Windows 95
		SendMessageA( g_tips, TTM_SETTIPTEXTCOLOR, RGB( 0, 0, 0 ), 0 );
		SendMessageA( g_tips, TTM_SETDELAYTIME, TTDT_INITIAL, 700 );
		SendMessageA( g_tips, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000 );
		auto tip = [&]( HWND h, const char *text ) {
			TOOLINFOA ti = {};
			ti.cbSize = TTTOOLINFOA_V2_SIZE;
			ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
			ti.hwnd = wnd;
			ti.uId = (UINT_PTR)h;
			ti.lpszText = (LPSTR)text;
			SendMessageA( g_tips, TTM_ADDTOOLA, 0, (LPARAM)&ti );
		};
		tip( g_list, "Every map the game can load. Click a High spec or Low spec box to tick it, "
			"or the column's title to tick the whole column. The ticks say what Bake, Fast bake, EQ bake and Delete work on." );
		tip( g_all, "Ticks High spec and Low spec for every map (maps made for rend2 are left out)." );
		tip( g_none, "Unticks everything." );
		tip( g_guess, "Only for old maps, made before DevoJK: adds 1-2 big, dim filler lights per room where a map comes out "
			"clearly darker than the original (light entities the original compile removed) - never out in the sun or "
			"under the sky. Maps lit for DevoJK don't need it. Applies to Bake, Fast bake and EQ bake; unticked every time the program starts." );
		tip( g_settings, "Options: close to tray, so closing the window keeps it baking in the notification area; "
			"go to sleep after the bake is finished." );
		tip( g_delete, "Moves the ticked bakes to the Recycle Bin: High spec ticked deletes the high spec file, "
			"Low spec the low spec file. Asks first." );
		tip( g_fastbake, "FOR TESTING ONLY - NOT FOR PLAYING. Looks very bad: few rays and bounces at a low "
			"resolution, so the light is blotchy, noisy and blurry. The game keeps using it whatever your quality "
			"settings, until Bake or EQ bake replaces it. To play, use EQ bake, or Bake." );
		tip( g_eqbake, "RECOMMENDED. Extreme quality bake of the ticked maps: the best light. Four times the rays "
			"and the deepest bounces, at resolution scale 12 or more. Takes hours per map (leave it overnight) and "
			"the files are big, 0.5 to 2 GB each. Use it whenever disk space and time allow it." );
		tip( g_prebake, "Normal quality, the same as the game's own bake, with your game settings (eternaljk.cfg). "
			"Use it when EQ bake takes too long or its files would be too big. The computer stays awake while it bakes." );
		tip( g_exit, "Closes the program. While baking it is Stop: ends the bake that is running." );
		tip( g_progress, "How far the whole bake is, over all the ticked maps." );
		return 0;
	}
	case WM_SIZE:
		Layout( LOWORD( lp ), HIWORD( lp ) );
		return 0;
	case WM_GETMINMAXINFO: {
		MINMAXINFO *mm = (MINMAXINFO *)lp;
		mm->ptMinTrackSize.x = 840;
		mm->ptMinTrackSize.y = 300;
		// maximized: the work area of the window's screen, not over the taskbar
		MONITORINFO mi = { sizeof( mi ) };
		if ( GetMonitorInfoA( MonitorFromWindow( wnd, MONITOR_DEFAULTTONEAREST ), &mi ) ) {
			mm->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
			mm->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
			mm->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
			mm->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
		}
		return 0;
	}
	case WM_COMMAND:
		switch ( LOWORD( wp ) ) {
		case ID_GUESS:
			g_guessLights = SendMessageA( g_guess, BM_GETCHECK, 0, 0 ) == BST_CHECKED;
			return 0;
		case ID_PREBAKE:
			StartPrebake( BAKE_NORMAL );
			return 0;
		case ID_FASTBAKE:
			StartPrebake( BAKE_FAST );
			return 0;
		case ID_EQBAKE:
			StartPrebake( BAKE_EXTREME );
			return 0;
		case ID_DELETE:
			if ( !g_worker )
				DeleteTicked();
			return 0;
		case ID_ALL:
		case ID_NONE:
		{
			// "All" ticks both for every map, leaving rend2 maps out (the game wouldn't
			// use their DevoGI lighting); "None" clears everything
			const bool all = LOWORD( wp ) == ID_ALL;
			for ( size_t i = 0; i < g_maps.size(); i++ ) {
				const bool on = all && !g_maps[i].rend2;
				SetTicks( (int)i, on, on );
			}
			return 0;
		}
		case ID_EXIT:
			if ( g_worker ) {	// "Stop": finish nothing more, end the bake that is running
				InterlockedExchange( &g_cancel, 1 );
				if ( g_child )
					TerminateProcess( g_child, 1 );
				return 0;
			}
			g_quitting = true;
			StopChecker();
			DestroyWindow( wnd );
			return 0;
		case ID_SETTINGS: {
			HMENU menu = CreatePopupMenu();
			AppendMenuA( menu, MF_STRING | ( g_closeToTray ? MF_CHECKED : MF_UNCHECKED ), ID_SET_TRAY,
				"Close to tray (closing the window keeps it running in the notification area)" );
			AppendMenuA( menu, MF_STRING | ( g_sleepAfterBake ? MF_CHECKED : MF_UNCHECKED ), ID_SET_SLEEP,
				"Go to sleep after the bake is finished" );
			RECT r;
			GetWindowRect( g_settings, &r );
			const int pick = TrackPopupMenu( menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_BOTTOMALIGN, r.left, r.top, 0, wnd, NULL );
			DestroyMenu( menu );
			if ( pick == ID_SET_TRAY ) {
				g_closeToTray = !g_closeToTray;
				SaveSettings();
			} else if ( pick == ID_SET_SLEEP ) {
				g_sleepAfterBake = !g_sleepAfterBake;
				SaveSettings();
			}
			return 0;
		}
		case ID_TRAY_OPEN:
			FromTray();
			return 0;
		case ID_TRAY_EXIT:
			FromTray();
			g_quitting = true;
			PostMessageA( wnd, WM_CLOSE, 0, 0 );
			return 0;
		}
		break;
	case WM_TRAY:
		if ( lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK ) {
			FromTray();
		} else if ( lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU ) {
			HMENU menu = CreatePopupMenu();
			AppendMenuA( menu, MF_STRING, ID_TRAY_OPEN, "Open" );
			AppendMenuA( menu, MF_STRING, ID_TRAY_EXIT, g_worker ? "Stop the bake and exit" : "Exit" );
			POINT pt;
			GetCursorPos( &pt );
			SetForegroundWindow( wnd );		// so the menu closes when clicking elsewhere
			TrackPopupMenu( menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, wnd, NULL );
			DestroyMenu( menu );
		}
		return 0;
	case WM_NOTIFY: {
		const NMHDR *nh = (const NMHDR *)lp;
		if ( nh->hwndFrom != g_list || g_worker )
			break;		// (no changing the ticks while a bake runs)
		if ( nh->code == NM_CLICK || nh->code == NM_DBLCLK ) {
			// a click on a High spec or Low spec cell ticks or unticks it
			LVHITTESTINFO hit = {};
			hit.pt = ( (const NMITEMACTIVATE *)lp )->ptAction;
			if ( ListView_SubItemHitTest( g_list, &hit ) >= 0 && hit.iItem >= 0 && (size_t)hit.iItem < g_tickHigh.size() ) {
				if ( hit.iSubItem == COL_HIGH )
					SetTicks( hit.iItem, !g_tickHigh[hit.iItem], g_tickLow[hit.iItem] != 0 );
				else if ( hit.iSubItem == COL_LOW )
					SetTicks( hit.iItem, g_tickHigh[hit.iItem] != 0, !g_tickLow[hit.iItem] );
			}
			return 0;
		}
		if ( nh->code == LVN_COLUMNCLICK ) {
			// a click on the High spec or Low spec header: the whole column, on or off
			// (rend2 maps stay as they are)
			const int col = ( (const NMLISTVIEW *)lp )->iSubItem;
			if ( col != COL_HIGH && col != COL_LOW )
				return 0;
			bool anyOff = false;
			for ( size_t i = 0; i < g_maps.size(); i++ )
				if ( !g_maps[i].rend2 && !( col == COL_HIGH ? g_tickHigh[i] : g_tickLow[i] ) )
					anyOff = true;
			for ( size_t i = 0; i < g_maps.size(); i++ ) {
				if ( g_maps[i].rend2 )
					continue;
				if ( col == COL_HIGH )
					SetTicks( (int)i, anyOff, g_tickLow[i] != 0 );
				else
					SetTicks( (int)i, g_tickHigh[i] != 0, anyOff );
			}
			return 0;
		}
		break;
	}
	case WM_BAKE_ROW:
		SetRow( (int)wp, COL_STATUS, (char *)lp );
		ListView_EnsureVisible( g_list, (int)wp, FALSE );
		free( (void *)lp );
		return 0;
	case WM_BAKE_PROGRESS:
		SendMessageA( g_progress, PBM_SETPOS, wp, 0 );
		return 0;
	case WM_BAKE_LINE:
		SetWindowTextA( g_status, (char *)lp );
		TrayTip( (char *)lp );
		free( (void *)lp );
		return 0;
	case WM_CHECK_PROGRESS: {
		if ( g_worker )
			return 0;
		char text[128];
		snprintf( text, sizeof( text ), "Checking baked maps for texture and shader changes... %d of %d", (int)wp + 1, (int)lp );
		SendMessageA( g_progress, PBM_SETPOS, lp > 0 ? (int)wp * 1000 / (int)lp : 0, 0 );
		SetWindowTextA( g_status, text );
		return 0;
	}
	case WM_CHECK_ROW:
		if ( (size_t)wp < g_changed.size() ) {
			g_changed[wp] = (int)lp;
			SetRow( (int)wp, COL_STATUS, StatusOf( g_maps[wp] ) + " - texture and shader change detected" );
		}
		return 0;
	case WM_CHECK_DONE: {
		if ( g_checker ) {
			WaitForSingleObject( g_checker, INFINITE );
			CloseHandle( g_checker );
			g_checker = NULL;
		}
		if ( g_worker || g_checkCancel )
			return 0;
		std::string list;
		int count = 0, which = 0;
		for ( size_t i = 0; i < g_changed.size(); i++ ) {
			if ( !g_changed[i] )
				continue;
			which |= g_changed[i];
			if ( count++ < 12 )
				list += "\n" + g_maps[i].bsp;
		}
		if ( !count ) {
			SendMessageA( g_progress, PBM_SETPOS, 0, 0 );
			SetWindowTextA( g_status, "The baked maps are up to date with their textures and shaders." );
			return 0;
		}
		if ( count > 12 )
			list += "\n...";
		SendMessageA( g_progress, PBM_SETPOS, 0, 0 );
		SetWindowTextA( g_status, "Texture and shader change detected." );
		const std::string text = "Texture and shader change detected. Rebake?\n" + list;
		if ( MessageBoxA( wnd, text.c_str(), "Precompile Shaders", MB_YESNO | MB_ICONQUESTION ) == IDYES ) {
			// tick just the versions that changed, map by map
			for ( size_t i = 0; i < g_maps.size(); i++ ) {
				const int c = i < g_changed.size() ? g_changed[i] : 0;
				SetTicks( (int)i, ( c & 1 ) != 0, ( c & 2 ) != 0 );
			}
			StartPrebake( BAKE_NORMAL );
		}
		return 0;
	}
	case WM_BAKE_DONE:
		WaitForSingleObject( g_worker, INFINITE );
		CloseHandle( g_worker );
		g_worker = NULL;
		StayAwake( false );
		SetBusy( false );
		SendMessageA( g_progress, PBM_SETPOS, g_cancel ? 0 : 1000, 0 );
		SetWindowTextA( g_status, g_cancel ? "Stopped." : "Done. Start the game - the maps load with their new lighting right away." );
		if ( g_inTray ) {	// tell it from the tray
			g_tray.uFlags = NIF_INFO | NIF_TIP;
			snprintf( g_tray.szTip, sizeof( g_tray.szTip ), "Precompile Shaders - %s", g_cancel ? "stopped" : "done" );
			snprintf( g_tray.szInfoTitle, sizeof( g_tray.szInfoTitle ), "Precompile Shaders" );
			snprintf( g_tray.szInfo, sizeof( g_tray.szInfo ), "%s", g_cancel ? "The bake was stopped." : "Bake done. The maps load with their new lighting right away." );
			g_tray.dwInfoFlags = NIIF_INFO;
			Shell_NotifyIconA( NIM_MODIFY, &g_tray );
		}
		// go to sleep, after 30 seconds to cancel it (not after a bake that was stopped)
		if ( g_sleepAfterBake && !g_cancel )
			ShowSleepPopup();
		return 0;
	case WM_CLOSE:
		if ( g_closeToTray && !g_quitting ) {
			ToTray();		// keeps running (and baking) in the notification area
			return 0;
		}
		StopChecker();
		if ( g_worker ) {
			if ( MessageBoxA( wnd, "A bake is still running. Stop it and exit?", "Precompile Shaders", MB_YESNO | MB_ICONQUESTION ) != IDYES ) {
				g_quitting = false;
				return 0;
			}
			InterlockedExchange( &g_cancel, 1 );
			if ( g_child )
				TerminateProcess( g_child, 1 );
			WaitForSingleObject( g_worker, 5000 );
		}
		DestroyWindow( wnd );
		return 0;
	case WM_DESTROY:
		if ( g_inTray ) {
			Shell_NotifyIconA( NIM_DELETE, &g_tray );
			g_inTray = false;
		}
		PostQuitMessage( 0 );
		return 0;
	}
	return DefWindowProcA( wnd, msg, wp, lp );
}

int WINAPI WinMain( HINSTANCE inst, HINSTANCE, LPSTR, int show )
{
	INITCOMMONCONTROLSEX icc = { sizeof( icc ), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS };
	InitCommonControlsEx( &icc );

	// the game folder: next to this program, or given on the command line
	g_game = ExeFolder();
	if ( __argc > 1 )
		g_game = __argv[1];
	g_compiler = ExeFolder() + "\\mapcompiler.exe";
	LoadSettings();
	if ( !FileExists( g_game + "\\base\\assets0.pk3" ) ) {
		MessageBoxA( NULL, "Put Precompile Shaders (and mapcompiler.exe) in the game folder,\n"
			"next to eternaljk.x86_64.exe and the base folder.", "Precompile Shaders", MB_OK | MB_ICONINFORMATION );
		return 1;
	}
	g_maps = FindMaps( g_game );
	for ( const MapEntry &m : g_maps )
		RenameOldBakes( m );

	WNDCLASSA wc = {};
	wc.lpfnWndProc = WndProc;
	wc.style = CS_DBLCLKS;
	wc.hInstance = inst;
	wc.hCursor = LoadCursor( NULL, IDC_ARROW );
	wc.hbrBackground = (HBRUSH)( COLOR_BTNFACE + 1 );
	wc.hIcon = LoadIcon( inst, MAKEINTRESOURCE( 1 ) );	// the oven, from precompile.rc
	if ( !wc.hIcon )
		wc.hIcon = LoadIcon( NULL, IDI_APPLICATION );
	wc.lpszClassName = "DevoPrecompile";
	RegisterClassA( &wc );
	g_wnd = CreateWindowA( wc.lpszClassName, "Precompile Shaders - DevoJK lighting",
		WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
		( GetSystemMetrics( SM_CXSCREEN ) - 960 ) / 2, ( GetSystemMetrics( SM_CYSCREEN ) - 560 ) / 2, 960, 560, NULL, NULL, inst, NULL );
	FillList();
	{
		// once the list is filled it has its vertical scrollbar: fit the columns again
		RECT rc;
		GetClientRect( g_wnd, &rc );
		Layout( rc.right - rc.left, rc.bottom - rc.top );
	}
	ShowWindow( g_wnd, show );
	g_changed.assign( g_maps.size(), 0 );
	if ( FileExists( g_compiler ) )
		g_checker = CreateThread( NULL, 0, Checker, NULL, 0, NULL );

	MSG m;
	while ( GetMessageA( &m, NULL, 0, 0 ) > 0 ) {
		// (the sleep countdown: Tab, Enter and Esc as in a dialog)
		if ( g_sleepWnd && IsDialogMessageA( g_sleepWnd, &m ) )
			continue;
		TranslateMessage( &m );
		DispatchMessageA( &m );
	}
	return 0;
}
