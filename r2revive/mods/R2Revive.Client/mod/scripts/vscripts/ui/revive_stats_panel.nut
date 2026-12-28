global function ReviveStatsPanel_Init
global function ReviveStatsPanel_Update

// R2Revive: the bottom panel of the lobby and the search screen. The stock one is the Networks row and chat. Revive has
// no Networks, so it shows only in a party (the party's row and chat), and outside one your recent stats take its place
// (resource/ui/menus/panels/revive_stats.res): tabs for the last 1, 10, 100 and 1000 games, a graph of pilot kills and
// deaths, and the numbers. The mouse over the graph picks the nearest point and shows that point's own numbers.
//
// The launcher sends them as `stats`, beside the rest of its state (ui/revive_link.nut), from your matches on Revive's
// servers. Until it does, and before your first such match, every value is empty ("--"). What this reads (the
// launcher's gamelink.ts, GameStats; REVIVE_FAKE_STATS=1 sends made-up ones):
//   stats.windows: [ { games, pilotKills, deaths, titanKills, wins, losses, graph: [ point ] } ]
//   point: { pilotKills, deaths, titanKills, games, wins, losses, map, mode }
//   stats.allTime: { pilotKills, deaths }, for the K/D's change beside it
// A window's `games` is the tab (1, 10, 100, 1000). Points go from oldest to newest, at most 20: one per minute for the
// last game, one per game for 10, and the average per game of every 5 games for 100 and every 50 for 1000. A point's
// `games`, `wins` and `losses` count the games in it; only a point that is one game has a `map` and a `mode`.
// DecodeJSON leaves out null fields, so a missing one is an unknown value.

const int RV_STATS_WINDOWS = 4
const int RV_STATS_POINTS = 20
const int RV_STATS_HOVER_ROWS = 5

// A point of the graph. -1 is an unknown number.
struct RvStatsPoint
{
	float kills
	float deaths
	float titanKills
	int games
	int wins
	int losses
	string map
	string mode

	// Where it is, in the panel's coordinates.
	float x
	float killsY
	float deathsY
}

struct RvStatsPanel
{
	var menu
	var panel
	var chatPanel
	var chatRow
	var graph
	var above // the item above the bottom panel, for controllers
	array<var> tabs
	array<var> killDots
	array<var> killLines // [i] joins dot i to dot i + 1
	array<var> deathDots
	array<var> deathLines
	var hoverPopup
	array<var> hoverElems // everything that shows only with the mouse over the graph, the pop-up too

	// What is on screen, to redraw only on a change.
	bool shownOnce
	bool inParty
	bool drawn
	int window
	int version
	array<int> area
	array<RvStatsPoint> points
	int hover = -1 // the point under the mouse
}

struct
{
	array<RvStatsPanel> panels
	int[RV_STATS_WINDOWS] games = [ 1, 10, 100, 1000 ]
	int window = 1 // the last 10 games; the lobby and the search screen share the choice
} file

// Call it after InitChatroom. `above` is the item a controller passes through on its way down to the bottom panel.
void function ReviveStatsPanel_Init( var menu, var above )
{
	RvStatsPanel p
	p.menu = menu
	p.panel = Hud_GetChild( menu, "ReviveStatsPanel" )
	p.chatPanel = Hud_GetChild( menu, "ChatroomPanel" )
	p.chatRow = Hud_GetChild( p.chatPanel, "ChatRoom" )
	p.graph = Hud_GetChild( p.panel, "Graph" )
	p.above = above

	for ( int i = 0; i < RV_STATS_WINDOWS; i++ )
	{
		var tab = Hud_GetChild( p.panel, "WindowTab" + i )
		RuiSetString( Hud_GetRui( tab ), "buttonText", file.games[ i ] == 1 ? "Last Game" : "Last " + file.games[ i ] + " Games" )
		Hud_AddEventHandler( tab, UIE_CLICK, RvStats_OnTabClick )
		Hud_SetNavUp( tab, above )
		p.tabs.append( tab )
	}

	for ( int i = 0; i < RV_STATS_POINTS; i++ )
	{
		p.killDots.append( Hud_GetChild( p.panel, "KillsDot" + i ) )
		p.deathDots.append( Hud_GetChild( p.panel, "DeathsDot" + i ) )
		if ( i == 0 )
			continue
		p.killLines.append( Hud_GetChild( p.panel, "KillsLine" + i ) )
		p.deathLines.append( Hud_GetChild( p.panel, "DeathsLine" + i ) )
	}

	p.hoverPopup = Hud_GetChild( p.panel, "HoverPopup" )
	p.hoverElems.append( p.hoverPopup )
	array<string> hoverNames = [ "HoverGuide", "HoverKillsRing", "HoverKillsDot", "HoverDeathsRing", "HoverDeathsDot" ]
	foreach ( string name in hoverNames )
		p.hoverElems.append( Hud_GetChild( p.panel, name ) )

	// The chat's Mute Room footer goes with the chat.
	foreach ( InputDef entry in uiGlobal.menuData[ menu ].footerData )
	{
		if ( entry.gamepadLabel != "#LB_MUTEROOM" && entry.gamepadLabel != "#LB_UNMUTEROOM" )
			continue
		bool functionref() stockCheck = entry.conditionCheckFunc
		entry.conditionCheckFunc = bool function() : ( stockCheck )
		{
			return PartyHasMembers() && ( stockCheck == null || stockCheck() )
		}
	}

	file.panels.append( p )
}

// Shows the party's panel or the stats, whichever fits now. Call it every frame while `menu` is open.
void function ReviveStatsPanel_Update( var menu )
{
	foreach ( RvStatsPanel p in file.panels )
	{
		if ( p.menu == menu )
			RvStats_Update( p )
	}
}

void function RvStats_Update( RvStatsPanel p )
{
	bool inParty = PartyHasMembers()
	Hud_SetVisible( p.chatPanel, inParty )
	Hud_SetVisible( p.panel, !inParty )

	// Footers are only redrawn on menu changes, and joining or leaving a party is not one. With a dialog open the
	// footers belong to the dialog; closing it redraws this menu's.
	if ( ( !p.shownOnce || inParty != p.inParty ) && uiGlobal.activeMenu == p.menu )
	{
		p.shownOnce = true
		p.inParty = inParty
		Hud_SetNavDown( p.above, inParty ? p.chatRow : p.tabs[ file.window ] )
		UpdateFooterOptions()
	}

	if ( inParty )
		return

	// The plot area moves with the resolution, and is only known once the menu has been laid out.
	array<int> area = RvStats_GraphArea( p )
	int version = ReviveLink_SocialVersion()
	bool redraw = !p.drawn || p.window != file.window || p.version != version || !RvStats_SameArea( p.area, area )
	if ( redraw )
	{
		p.drawn = true
		p.window = file.window
		p.version = version
		p.area = area
		RvStats_Draw( p )
	}

	int hover = RvStats_HoveredPoint( p )
	if ( !redraw && hover == p.hover )
		return
	p.hover = hover
	RvStats_DrawHover( p )
}

void function RvStats_OnTabClick( var button )
{
	file.window = int( Hud_GetScriptID( button ) )
}

// The plot area in the panel's coordinates: x, y, width, height.
array<int> function RvStats_GraphArea( RvStatsPanel p )
{
	int x = Hud_GetAbsX( p.graph ) - Hud_GetAbsX( p.panel )
	int y = Hud_GetAbsY( p.graph ) - Hud_GetAbsY( p.panel )
	array<int> area = [ x, y, Hud_GetWidth( p.graph ), Hud_GetHeight( p.graph ) ]
	return area
}

bool function RvStats_SameArea( array<int> a, array<int> b )
{
	if ( a.len() != b.len() )
		return false
	for ( int i = 0; i < a.len(); i++ )
	{
		if ( a[ i ] != b[ i ] )
			return false
	}
	return true
}

// The launcher's stats for the chosen window; an empty table when there are none.
table function RvStats_Window()
{
	table stats = ReviveJson_Table( ReviveLink_Social(), "stats" )
	foreach ( entry in ReviveJson_Array( stats, "windows" ) )
	{
		if ( type( entry ) != "table" )
			continue
		table window = expect table( entry )
		if ( ReviveJson_Int( window, "games", 0 ) == file.games[ file.window ] )
			return window
	}
	return {}
}

void function RvStats_Draw( RvStatsPanel p )
{
	for ( int i = 0; i < RV_STATS_WINDOWS; i++ )
		Hud_SetSelected( p.tabs[ i ], i == file.window )
	Hud_SetNavDown( p.above, p.tabs[ file.window ] )

	table window = RvStats_Window()
	int kills = ReviveJson_Int( window, "pilotKills", -1 )
	int deaths = ReviveJson_Int( window, "deaths", -1 )
	int wins = ReviveJson_Int( window, "wins", -1 )
	int losses = ReviveJson_Int( window, "losses", -1 )

	RvStats_SetCount( p, "PilotKillsValue", kills )
	RvStats_SetCount( p, "DeathsValue", deaths )
	RvStats_SetCount( p, "TitanKillsValue", ReviveJson_Int( window, "titanKills", -1 ) )
	RvStats_SetCount( p, "WinsValue", wins )
	RvStats_SetCount( p, "LossesValue", losses )

	RvStats_DrawKD( p, RvStats_KD( window ) )

	// The share of decided games won.
	string winPercent = "--"
	if ( wins >= 0 && losses >= 0 && wins + losses > 0 )
		winPercent = Localize( "#STATS_PERCENTAGE", string( int( 100.0 * wins / ( wins + losses ) + 0.5 ) ) )
	Hud_SetText( Hud_GetChild( p.panel, "WinPercentValue" ), winPercent )

	RvStats_DrawGraph( p, RvStats_Points( window ) )
}

// Pilot kills per death; without a death, the kills. -1 when unknown.
float function RvStats_KD( table counts )
{
	int kills = ReviveJson_Int( counts, "pilotKills", -1 )
	int deaths = ReviveJson_Int( counts, "deaths", -1 )
	if ( kills < 0 || deaths < 0 )
		return -1.0
	return float( kills ) / float( deaths > 0 ? deaths : 1 )
}

// The K/D and, smaller beside it, how far it is above (green) or below (red) your all-time K/D.
void function RvStats_DrawKD( RvStatsPanel p, float kd )
{
	var value = Hud_GetChild( p.panel, "KDValue" )
	Hud_SetText( value, RvStats_KDText( kd ) )

	float allTime = RvStats_KD( ReviveJson_Table( ReviveJson_Table( ReviveLink_Social(), "stats" ), "allTime" ) )
	var change = Hud_GetChild( p.panel, "KDChange" )
	bool known = kd >= 0.0 && allTime > 0.0
	Hud_SetVisible( change, known )
	if ( !known )
		return

	float exact = ( kd / allTime - 1.0 ) * 100.0
	int percent = int( exact + ( exact < 0.0 ? -0.5 : 0.5 ) )
	if ( percent > 999 ) // the room there is
		percent = 999
	Hud_SetText( change, Localize( "#STATS_PERCENTAGE", ( percent > 0 ? "+" : "" ) + percent ) )
	if ( percent > 0 )
		Hud_SetColor( change, 120, 225, 130, 255 )
	else if ( percent < 0 )
		Hud_SetColor( change, 255, 125, 115, 255 )
	else
		Hud_SetColor( change, 240, 240, 240, 128 )

	// Pinned to the number's left edge, where a negative offset goes right.
	Hud_SetX( change, -( Hud_GetTextWidth( value ) + ContentScaledXAsInt( 8 ) ) )
}

string function RvStats_KDText( float kd )
{
	if ( kd < 0.0 )
		return "--"
	return kd < 10.0 ? format( "%.2f", kd ) : format( "%.1f", kd )
}

void function RvStats_SetCount( RvStatsPanel p, string name, int value )
{
	Hud_SetText( Hud_GetChild( p.panel, name ), value >= 0 ? string( value ) : "--" )
}

void function RvStats_DrawGraph( RvStatsPanel p, array<RvStatsPoint> points )
{
	p.points = points
	int count = points.len()
	bool empty = count == 0

	// Both series share one scale.
	float highest = 0.0
	foreach ( RvStatsPoint point in points )
	{
		highest = max( highest, point.kills )
		highest = max( highest, point.deaths )
	}
	int top = RvStats_AxisTop( highest )

	float left = float( p.area[ 0 ] )
	float bottom = float( p.area[ 1 ] + p.area[ 3 ] )
	float width = float( p.area[ 2 ] )
	float height = float( p.area[ 3 ] )
	array<float> xs
	array<float> killYs
	array<float> deathYs
	for ( int i = 0; i < count; i++ )
	{
		// A single point sits in the middle.
		RvStatsPoint point = points[ i ]
		point.x = left + ( count > 1 ? width * i / ( count - 1 ) : width * 0.5 )
		point.killsY = bottom - height * point.kills / top
		point.deathsY = bottom - height * point.deaths / top
		xs.append( point.x )
		killYs.append( point.killsY )
		deathYs.append( point.deathsY )
	}

	Hud_SetVisible( Hud_GetChild( p.panel, "GraphEmpty" ), empty )
	Hud_SetVisible( Hud_GetChild( p.panel, "GridMiddle" ), !empty ) // it would run through the empty graph's text
	Hud_SetText( Hud_GetChild( p.panel, "AxisTop" ), empty ? "" : string( top ) )
	Hud_SetText( Hud_GetChild( p.panel, "AxisMiddle" ), empty ? "" : string( top / 2 ) )

	string caption = "Per game"
	switch ( file.games[ file.window ] )
	{
		case 1:
			caption = "Per minute"
			break
		case 100:
			caption = "Average per game, every 5 games"
			break
		case 1000:
			caption = "Average per game, every 50 games"
			break
	}
	bool oneGame = file.games[ file.window ] == 1
	Hud_SetText( Hud_GetChild( p.panel, "GraphCaption" ), caption )
	Hud_SetText( Hud_GetChild( p.panel, "GraphFrom" ), oneGame ? "Start" : "Oldest" )
	Hud_SetText( Hud_GetChild( p.panel, "GraphTo" ), oneGame ? "End" : "Newest" )

	RvStats_DrawSeries( p.deathDots, p.deathLines, xs, deathYs )
	RvStats_DrawSeries( p.killDots, p.killLines, xs, killYs )
}

// The window's graph; the newest RV_STATS_POINTS when there are more.
array<RvStatsPoint> function RvStats_Points( table window )
{
	array<RvStatsPoint> points
	foreach ( entry in ReviveJson_Array( window, "graph" ) )
	{
		if ( type( entry ) != "table" )
			continue
		table data = expect table( entry )
		RvStatsPoint point
		point.kills = RvStats_Number( data, "pilotKills" )
		point.deaths = RvStats_Number( data, "deaths" )
		point.titanKills = RvStats_Number( data, "titanKills" )
		point.games = ReviveJson_Int( data, "games", -1 )
		point.wins = ReviveJson_Int( data, "wins", -1 )
		point.losses = ReviveJson_Int( data, "losses", -1 )
		point.map = ReviveJson_String( data, "map" )
		point.mode = ReviveJson_String( data, "mode" )
		if ( point.kills >= 0.0 && point.deaths >= 0.0 )
			points.append( point )
	}
	while ( points.len() > RV_STATS_POINTS )
		points.remove( 0 )
	return points
}

// A number that may be an average; a whole one comes as an int all the same. -1 when unknown.
float function RvStats_Number( table data, string key )
{
	if ( ( key in data ) && type( data[ key ] ) == "float" )
		return expect float( data[ key ] )
	return float( ReviveJson_Int( data, key, -1 ) )
}

// The top of the scale: an even number, so the middle line has a whole one too.
int function RvStats_AxisTop( float highest )
{
	array<int> tops = [ 2, 4, 6, 8, 10, 14, 20, 30, 40, 50, 60, 80, 100 ]
	foreach ( int top in tops )
	{
		if ( highest <= float( top ) )
			return top
	}
	return ( int( highest ) / 100 + 1 ) * 100
}

// Dots joined by lines, as on the stock Stats page (ui/menu_stats_overview.nut, PlotKDPointsOnGraph).
void function RvStats_DrawSeries( array<var> dots, array<var> lines, array<float> xs, array<float> ys )
{
	for ( int i = 0; i < RV_STATS_POINTS; i++ )
	{
		bool used = i < xs.len()
		Hud_SetVisible( dots[ i ], used )
		if ( i > 0 )
			Hud_SetVisible( lines[ i - 1 ], used )
		if ( !used )
			continue

		RvStats_Center( dots[ i ], xs[ i ], ys[ i ] )
		if ( i == 0 )
			continue

		// A flat line as long as the gap, centred between the two points and turned around its centre.
		float dx = xs[ i ] - xs[ i - 1 ]
		float dy = ys[ i ] - ys[ i - 1 ]
		var line = lines[ i - 1 ]
		Hud_SetWidth( line, int( sqrt( dx * dx + dy * dy ) + 0.5 ) )
		Hud_SetRotation( line, 180.0 - atan( dy / dx ) * RAD_TO_DEG )
		RvStats_Center( line, ( xs[ i ] + xs[ i - 1 ] ) * 0.5, ( ys[ i ] + ys[ i - 1 ] ) * 0.5 )
	}
}

// The point nearest to the mouse from side to side while it is over the graph, else -1.
int function RvStats_HoveredPoint( RvStatsPanel p )
{
	int count = p.points.len()
	int width = p.area[ 2 ]
	if ( count == 0 || width <= 0 || uiGlobal.activeMenu != p.menu || IsControllerModeActive() )
		return -1

	// In the window's pixels, as the panels' positions are; null while another window is in front.
	vector ornull cursor = NSGetCursorPosition()
	if ( cursor == null )
		return -1
	expect vector( cursor )

	// A little around the graph counts too: the first and last points are on its edges.
	float x = cursor.x - Hud_GetAbsX( p.graph )
	float y = cursor.y - Hud_GetAbsY( p.graph )
	int margin = ContentScaledXAsInt( 16 )
	if ( x < -margin || x > width + margin || y < -margin || y > p.area[ 3 ] + margin )
		return -1

	int nearest = int( x / width * ( count - 1 ) + 0.5 )
	if ( nearest < 0 )
		return 0
	return nearest < count ? nearest : count - 1
}

void function RvStats_DrawHover( RvStatsPanel p )
{
	foreach ( var elem in p.hoverElems )
		Hud_SetVisible( elem, p.hover >= 0 )
	if ( p.hover < 0 )
		return

	RvStatsPoint point = p.points[ p.hover ]
	RvStats_Center( Hud_GetChild( p.panel, "HoverGuide" ), point.x, p.area[ 1 ] + p.area[ 3 ] * 0.5 )
	RvStats_Center( Hud_GetChild( p.panel, "HoverKillsRing" ), point.x, point.killsY )
	RvStats_Center( Hud_GetChild( p.panel, "HoverKillsDot" ), point.x, point.killsY )
	RvStats_Center( Hud_GetChild( p.panel, "HoverDeathsRing" ), point.x, point.deathsY )
	RvStats_Center( Hud_GetChild( p.panel, "HoverDeathsDot" ), point.x, point.deathsY )

	// Right of the point, or left of it where that would leave the graph.
	int gap = ContentScaledXAsInt( 20 )
	int popupWidth = Hud_GetWidth( p.hoverPopup )
	int popupX = int( point.x ) + gap
	if ( popupX + popupWidth > p.area[ 0 ] + p.area[ 2 ] )
		popupX = int( point.x ) - gap - popupWidth
	Hud_SetPos( p.hoverPopup, popupX, p.area[ 1 ] )

	int games = file.games[ p.window ]
	bool average = games > 10
	string title
	string result = ""
	// The first two rows have the series' dots in the layout. At most RV_STATS_HOVER_ROWS.
	array<string> labels = [ "Pilot Kills", "Deaths", "Titan Kills" ]
	array<string> values = [ RvStats_PointText( point.kills, average ), RvStats_PointText( point.deaths, average ), RvStats_PointText( point.titanKills, average ) ]
	if ( games == 1 )
	{
		title = "Minute " + ( p.hover + 1 )
	}
	else
	{
		labels.append( "K/D" )
		values.append( RvStats_KDText( point.deaths > 0.0 ? point.kills / point.deaths : point.kills ) )
	}

	if ( games == 10 )
	{
		title = point.map != "" ? Localize( GetMapDisplayName( point.map ) ) : "Game " + ( p.hover + 1 )
		if ( point.wins > 0 )
			result = "Win"
		else if ( point.losses > 0 )
			result = "Loss"
		else if ( point.wins == 0 && point.losses == 0 )
			result = "Draw"
		if ( point.mode in GAMETYPE_TEXT )
		{
			labels.append( "Mode" )
			values.append( Localize( GAMETYPE_TEXT[ point.mode ] ) )
		}
	}
	else if ( average )
	{
		title = point.games > 0 ? "Average of " + point.games + " Games" : "Average"
		if ( point.games > 0 && point.wins >= 0 )
		{
			labels.append( "Games Won" )
			values.append( point.wins + " of " + point.games )
		}
	}

	Hud_SetText( Hud_GetChild( p.hoverPopup, "Title" ), title )
	Hud_SetText( Hud_GetChild( p.hoverPopup, "Result" ), result )
	for ( int i = 0; i < RV_STATS_HOVER_ROWS; i++ )
	{
		Hud_SetText( Hud_GetChild( p.hoverPopup, "Label" + i ), i < labels.len() ? labels[ i ] : "" )
		Hud_SetText( Hud_GetChild( p.hoverPopup, "Value" + i ), i < values.len() ? values[ i ] : "" )
	}

	// The title, the rows and a little room below (panels/revive_stats_hover.res).
	int popupHeight = ContentScaledYAsInt( 37 + 20 * labels.len() )
	Hud_SetHeight( Hud_GetChild( p.hoverPopup, "Back" ), popupHeight )
	Hud_SetHeight( Hud_GetChild( p.hoverPopup, "EdgeLeft" ), popupHeight )
	Hud_SetHeight( Hud_GetChild( p.hoverPopup, "EdgeRight" ), popupHeight )
	var edgeBottom = Hud_GetChild( p.hoverPopup, "EdgeBottom" )
	Hud_SetPos( edgeBottom, 0, popupHeight - Hud_GetHeight( edgeBottom ) )
}

string function RvStats_PointText( float value, bool average )
{
	if ( value < 0.0 )
		return "--"
	return average ? format( "%.1f", value ) : string( int( value + 0.5 ) )
}

void function RvStats_Center( var elem, float x, float y )
{
	Hud_SetPos( elem, int( x - Hud_GetWidth( elem ) * 0.5 + 0.5 ), int( y - Hud_GetHeight( elem ) * 0.5 + 0.5 ) )
}
