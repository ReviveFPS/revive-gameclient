untyped

// Debug probe for accuracy, temporary: can this client see its own projectiles, and which weapon fired each? A hit from a
// projectile reaches the client with no weapon, so the accuracy script guesses from the gun in hand; if the projectiles
// are visible here, a hit can instead be matched to the one nearest where its damage landed.
// Each frame it lists the local player's projectiles (nobody else's): new and gone ones are raw lines in the shots file,
// and the accuracy script asks for the nearest one on every hit line. Untyped so that a lookup missing on the client fails
// here at run time, inside a try, instead of failing the script compile. Remove once decided.

global function R2R_Probe_Think
global function R2R_Probe_Tag

const R2R_PROBE_KEEP = 2.0 // seconds a gone projectile stays matchable: splash and the Thunderbolt's zaps come late

struct {
	var tracked = null // tables { ent, w, cls, pos, born, seen, gone }; var, set on first use, to stay clear of typed arrays
	bool failed = false
	int errors = 0
} file

function R2R_Probe_Think( player )
{
	if ( file.failed || !IsValid( player ) )
		return
	if ( file.tracked == null )
		file.tracked = []

	try
	{
		Probe_Scan( player )
	}
	catch ( ex )
	{
		Probe_Error( "think", ex )
	}
}

function Probe_Scan( player )
{
	local projectiles
	try
	{
		projectiles = GetProjectileArrayEx( "any", TEAM_ANY, TEAM_ANY, player.GetOrigin(), -1 )
	}
	catch ( ex )
	{
		file.failed = true
		Probe_Write( { probe = "unavailable", message = "" + ex } )
		return
	}

	local now = Time()
	local others = 0
	foreach ( p in projectiles )
	{
		if ( !IsValid( p ) )
			continue
		if ( p.GetOwner() != player )
		{
			others++
			continue
		}

		local entry = Probe_Find( p )
		if ( entry == null )
		{
			local name = ""
			try
			{
				name = p.ProjectileGetWeaponClassName()
			}
			catch ( ex )
			{
				name = "?"
			}
			entry = { ent = p, w = name, cls = p.GetClassName(), pos = p.GetOrigin(), born = now, seen = now, gone = false }
			file.tracked.append( entry )
			Probe_Write( { probe = "new", w = name, cls = entry.cls, others = others } )
		}
		entry.pos = p.GetOrigin()
		entry.seen = now
	}

	local kept = []
	foreach ( entry in file.tracked )
	{
		if ( !entry.gone && !IsValid( entry.ent ) )
		{
			entry.gone = true
			Probe_Write( { probe = "gone", w = entry.w, life = Probe_Round( entry.seen - entry.born ) } )
		}
		if ( !entry.gone || now - entry.seen <= R2R_PROBE_KEEP )
			kept.append( entry )
	}
	file.tracked = kept
}

// Adds to a hit's raw line the tracked projectile nearest where the damage landed: its weapon ("pw"), how far it was in
// meters ("pm") and whether it was already gone ("pg"); "pw" is "" when none is tracked
function R2R_Probe_Tag( line, damagePosition )
{
	try
	{
		if ( file.tracked == null )
			file.tracked = []
		local best = null
		local bestDist = 0.0
		foreach ( entry in file.tracked )
		{
			local dist = Distance( entry.pos, damagePosition )
			if ( best == null || dist < bestDist )
			{
				best = entry
				bestDist = dist
			}
		}

		if ( best == null )
		{
			line[ "pw" ] <- ""
			return
		}
		line[ "pw" ] <- best.w
		line[ "pm" ] <- Probe_Round( bestDist * 0.0254 )
		if ( best.gone )
			line[ "pg" ] <- 1
	}
	catch ( ex )
	{
		Probe_Error( "tag", ex )
	}
}

function Probe_Find( ent )
{
	foreach ( entry in file.tracked )
	{
		if ( entry.ent == ent )
			return entry
	}
	return null
}

function Probe_Round( value )
{
	return floor( value * 10.0 + 0.5 ) / 10.0
}

function Probe_Write( line )
{
	line[ "t" ] <- floor( Time() * 100.0 + 0.5 ) / 100.0
	R2R_ShotsAppend( EncodeJSON( line ) )
}

function Probe_Error( what, ex )
{
	file.errors++
	if ( file.errors <= 20 )
		Probe_Write( { probe = "error", what = what, message = "" + ex } )
}
