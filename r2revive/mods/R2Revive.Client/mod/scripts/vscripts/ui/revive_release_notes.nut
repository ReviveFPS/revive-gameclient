global function ReviveReleaseNotes_Request
global function ReviveReleaseNotes_State
global function ReviveReleaseNotes_Revision
global function ReviveReleaseNotes_Notes
global function ReviveReleaseNotes_NewestVersion

// R2Revive: Revive's release notes, for the main menu's tile (panel_mainmenu.nut) and the Release Notes screen
// (menu_revive_release_notes.nut). One list holds the client's and the server's releases, each with its version
// number, newest first: r2revive/release-notes.json in the R2Revive repo, published to the client feed by
// .github/workflows/release-notes.yml whenever it changes on main. The game reads the published copy, so a server
// release shows up without a client release.
// The download uses Northstar's script HTTP (Northstar.CustomServers sh_northstar_http_requests.gnut, public IPv4
// hosts only). A failed refresh keeps the copy the game already has.
// Testing aid: a game started with -allowlocalhttp (the development launcher with REVIVE_LOCAL_NOTES=1) asks this PC
// first, every time, and the feed only when nothing answers here.

global enum eReviveNotesState
{
	NONE,
	LOADING,
	READY,
	FAILED
}

global struct ReviveReleaseNote
{
	string kind // "client" or "server"
	string version
	string date // 2026-12-07
	array<string> lines
}

const string RV_NOTES_URL = "https://launcher.revivefps.com/client/release-notes.json"
const string RV_NOTES_LOCAL_URL = "http://127.0.0.1:37015/release-notes.json" // revive-platform localnotes.ts
const float RV_NOTES_MAX_AGE = 300.0 // seconds before the main menu asks again
const int RV_NOTES_TIMEOUT = 10 // seconds
const int RV_NOTES_MAX = 200 // releases read from the file; the screen shows the newest ones
const int RV_NOTES_MAX_LINES = 30 // per release
const int RV_NOTES_MAX_LINE_LENGTH = 300

struct
{
	array<ReviveReleaseNote> notes
	bool loaded = false
	bool loading = false
	bool failed = false
	float loadedAt = 0.0
	int revision = 0
	bool fromThisPC = false // the request under way asks this PC
} file

// Asks for the notes unless a request is under way or the copy at hand is fresh.
void function ReviveReleaseNotes_Request()
{
	if ( file.loading )
		return
	bool fromThisPC = NSIsLocalHttpAllowed()
	if ( !fromThisPC && file.loaded && Time() - file.loadedAt < RV_NOTES_MAX_AGE )
		return

	RvNotes_Download( fromThisPC )
}

void function RvNotes_Download( bool fromThisPC )
{
	HttpRequest request
	request.method = HttpRequestMethod.GET
	request.url = fromThisPC ? RV_NOTES_LOCAL_URL : RV_NOTES_URL
	request.timeout = RV_NOTES_TIMEOUT

	file.loading = true
	file.failed = false
	file.fromThisPC = fromThisPC
	if ( !NSHttpRequest( request, RvNotes_OnResponse, RvNotes_OnFailure ) )
	{
		file.loading = false
		file.failed = true
	}
}

int function ReviveReleaseNotes_State()
{
	if ( file.loaded )
		return eReviveNotesState.READY
	if ( file.loading )
		return eReviveNotesState.LOADING
	if ( file.failed )
		return eReviveNotesState.FAILED
	return eReviveNotesState.NONE
}

// Goes up each time a copy of the notes is taken in.
int function ReviveReleaseNotes_Revision()
{
	return file.revision
}

// Newest first, as written in the file.
array<ReviveReleaseNote> function ReviveReleaseNotes_Notes()
{
	return file.notes
}

// The version of the newest "client" or "server" release in the notes; "" when there is none.
string function ReviveReleaseNotes_NewestVersion( string kind )
{
	foreach ( ReviveReleaseNote note in file.notes )
	{
		if ( note.kind == kind )
			return note.version
	}
	return ""
}

void function RvNotes_OnResponse( HttpRequestResponse response )
{
	file.loading = false

	if ( !NSIsSuccessHttpCode( response.statusCode ) )
	{
		printt( "Revive release notes: HTTP", response.statusCode )
		file.failed = true
		return
	}

	array<ReviveReleaseNote> notes = RvNotes_Parse( response.body )
	if ( notes.len() == 0 )
	{
		printt( "Revive release notes: no releases in the file" )
		file.failed = true
		return
	}

	file.notes = notes
	file.loaded = true
	file.loadedAt = Time()
	file.revision++
}

void function RvNotes_OnFailure( HttpRequestFailure failure )
{
	printt( "Revive release notes:", failure.errorMessage )
	if ( file.fromThisPC )
	{
		RvNotes_Download( false )
		return
	}
	file.loading = false
	file.failed = true
}

// { "notes": [ { "kind": "client", "version": "0.3.7", "date": "2026-12-08", "lines": [ "..." ] }, ... ] }
// Entries that are not a release (no kind, no version, no lines) are left out.
array<ReviveReleaseNote> function RvNotes_Parse( string body )
{
	array<ReviveReleaseNote> notes
	table root = DecodeJSON( body )

	foreach ( entry in ReviveJson_Array( root, "notes" ) )
	{
		if ( notes.len() >= RV_NOTES_MAX )
			break
		if ( type( entry ) != "table" )
			continue
		table data = expect table( entry )

		ReviveReleaseNote note
		note.kind = ReviveJson_String( data, "kind" )
		note.version = ReviveJson_String( data, "version" )
		note.date = ReviveJson_String( data, "date" )
		if ( ( note.kind != "client" && note.kind != "server" ) || note.version == "" || note.version.len() > 20 || note.date.len() > 20 )
			continue

		foreach ( line in ReviveJson_Array( data, "lines" ) )
		{
			if ( note.lines.len() >= RV_NOTES_MAX_LINES )
				break
			if ( type( line ) != "string" )
				continue
			string text = expect string( line )
			if ( text == "" )
				continue
			if ( text.len() > RV_NOTES_MAX_LINE_LENGTH )
				text = text.slice( 0, RV_NOTES_MAX_LINE_LENGTH )
			note.lines.append( text )
		}

		if ( note.lines.len() > 0 )
			notes.append( note )
	}

	return notes
}
