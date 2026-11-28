global function ReviveLink_Connected
global function ReviveLink_SocialVersion
global function ReviveLink_Social
global function ReviveLink_Do
global function ReviveJson_String
global function ReviveJson_Bool
global function ReviveJson_Int
global function ReviveJson_Table
global function ReviveJson_Count
global function ReviveJson_Array

// R2Revive (2F): the game's link to the Revive launcher, for UI scripts. The launcher sends the friends and party state
// its Party page shows (JSON: {connection, state, chat}), and runs the actions the game asks for through revive-api, so
// the game never holds the Revive session. Natives: R2Revive primedev/r2revive/gamelink.cpp.
// DecodeJSON leaves out null fields, so read decoded tables with the ReviveJson_ helpers.

struct
{
	int version = -1
	table social
	table< int, table > results
} file

bool function ReviveLink_Connected()
{
	return R2R_LinkConnected()
}

// Goes up each time the launcher sends new state.
int function ReviveLink_SocialVersion()
{
	return R2R_LinkSocialVersion()
}

// The launcher's latest {connection, state, chat}; an empty table before the first.
table function ReviveLink_Social()
{
	int version = R2R_LinkSocialVersion()
	if ( version != file.version )
	{
		file.version = version
		string json = R2R_LinkSocial()
		if ( json == "" )
			file.social = {}
		else
			file.social = DecodeJSON( json )
	}
	return file.social
}

// Runs one action ({kind, ...}) through the launcher and waits for its answer, {ok, error}. Call it in a thread.
table function ReviveLink_Do( table action )
{
	int id = R2R_LinkAction( EncodeJSON( action ) )
	if ( id == 0 )
		return { ok = false, error = "Start Titanfall 2 from the Revive launcher to use friends and parties." }

	for ( int i = 0; i < 100; i++ )
	{
		ReviveLink_TakeResults()
		if ( id in file.results )
		{
			table result = file.results[ id ]
			delete file.results[ id ]
			return result
		}
		wait 0.1
	}
	return { ok = false, error = "The Revive launcher did not answer. Try again." }
}

void function ReviveLink_TakeResults()
{
	while ( true )
	{
		string json = R2R_LinkNextResult()
		if ( json == "" )
			return
		table result = DecodeJSON( json )
		int id = ReviveJson_Int( result, "id", 0 )
		if ( id == 0 )
			continue
		// An answer that came after its wait gave up stays here; a handful at most.
		file.results[ id ] <- result
	}
}

string function ReviveJson_String( table t, string key )
{
	if ( !( key in t ) || type( t[ key ] ) != "string" )
		return ""
	return expect string( t[ key ] )
}

bool function ReviveJson_Bool( table t, string key )
{
	if ( !( key in t ) || type( t[ key ] ) != "bool" )
		return false
	return expect bool( t[ key ] )
}

int function ReviveJson_Int( table t, string key, int fallback )
{
	// Respawn's type() says "int" (stock Squirrel says "integer").
	if ( !( key in t ) || ( type( t[ key ] ) != "int" && type( t[ key ] ) != "integer" ) )
		return fallback
	return expect int( t[ key ] )
}

table function ReviveJson_Table( table t, string key )
{
	if ( !( key in t ) || type( t[ key ] ) != "table" )
		return {}
	return expect table( t[ key ] )
}

// The length of an array field; 0 when missing.
int function ReviveJson_Count( table t, string key )
{
	return ReviveJson_Array( t, key ).len()
}

// An array field (the compiler cannot loop over an untyped value, so callers loop over this); empty when missing.
array function ReviveJson_Array( table t, string key )
{
	if ( !( key in t ) || type( t[ key ] ) != "array" )
		return []
	return expect array( t[ key ] )
}
