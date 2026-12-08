resource/ui/menus/panels/revive_stats.res
{
	// R2Revive: your recent stats, in the place of the stock Networks panel (panels/chatroom.res) while you are not in a
	// party. In lobby.menu and search.menu; filled by ui/revive_stats_panel.nut. The graph is drawn like the stock Stats
	// page's (viewstats_overview.menu): dots joined by rotated line images, at most 20 points a series.

	Box
	{
		ControlName				RuiPanel
		xpos					%5
		wide					%90
		tall					308
		visible					1
		rui						"ui/basic_border_box.rpak"
	}

	// The time windows; script sets the texts. Not the stock TabButton: its class belongs to tabbed menus.
	WindowTab0
	{
		ControlName				RuiButton
		xpos					-16
		ypos					-10
		zpos					3
		wide					240
		tall					40
		visible					1
		enabled					1
		style					RuiButton
		rui						"ui/tab_button.rpak"
		labelText				""
		scriptID				0
		navRight				WindowTab1
		pin_to_sibling			Box
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	WindowTab1
	{
		ControlName				RuiButton
		zpos					3
		wide					240
		tall					40
		visible					1
		enabled					1
		style					RuiButton
		rui						"ui/tab_button.rpak"
		labelText				""
		scriptID				1
		navLeft					WindowTab0
		navRight				WindowTab2
		pin_to_sibling			WindowTab0
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_RIGHT
	}

	WindowTab2
	{
		ControlName				RuiButton
		zpos					3
		wide					240
		tall					40
		visible					1
		enabled					1
		style					RuiButton
		rui						"ui/tab_button.rpak"
		labelText				""
		scriptID				2
		navLeft					WindowTab1
		navRight				WindowTab3
		pin_to_sibling			WindowTab1
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_RIGHT
	}

	WindowTab3
	{
		ControlName				RuiButton
		zpos					3
		wide					240
		tall					40
		visible					1
		enabled					1
		style					RuiButton
		rui						"ui/tab_button.rpak"
		labelText				""
		scriptID				3
		navLeft					WindowTab2
		pin_to_sibling			WindowTab2
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_RIGHT
	}

	// The plot area: script places the dots and lines over it.
	Graph
	{
		ControlName				ImagePanel
		xpos					-72
		ypos					-92
		zpos					1
		wide					%50
		tall					172
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"255 255 255 6"
		pin_to_sibling			Box
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	GridTop
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					2
		wide					%50
		tall					1
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"255 255 255 28"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	GridMiddle
	{
		ControlName				ImagePanel
		xpos					0
		ypos					-86
		zpos					2
		wide					%50
		tall					1
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"255 255 255 28"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	GridBottom
	{
		ControlName				ImagePanel
		xpos					0
		ypos					-171
		zpos					2
		wide					%50
		tall					1
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"255 255 255 80"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	AxisTop
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					8
		ypos					12
		wide					48
		tall					24
		font					Default_21
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_LEFT
	}

	AxisMiddle
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					8
		ypos					-74
		wide					48
		tall					24
		font					Default_21
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_LEFT
	}

	AxisBottom
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					8
		ypos					-159
		wide					48
		tall					24
		font					Default_21
		labelText				"0"
		textAlignment			east
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_LEFT
	}

	// The legend, from the graph's own images: the game draws the same color darker on vgui/white.
	LegendKillsMark
	{
		ControlName				ImagePanel
		xpos					0
		ypos					20
		zpos					2
		wide					20
		tall					4
		visible					1
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	LegendKillsMarkDot
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					3
		wide					9
		tall					9
		visible					1
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
		pin_to_sibling			LegendKillsMark
		pin_corner_to_sibling	CENTER
		pin_to_sibling_corner	CENTER
	}

	LegendKills
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					-26
		ypos					30
		wide					120
		tall					24
		font					Default_21
		labelText				"Pilot Kills"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	LegendDeathsMark
	{
		ControlName				ImagePanel
		xpos					-150
		ypos					20
		zpos					2
		wide					20
		tall					4
		visible					1
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	LegendDeathsMarkDot
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					3
		wide					9
		tall					9
		visible					1
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
		pin_to_sibling			LegendDeathsMark
		pin_corner_to_sibling	CENTER
		pin_to_sibling_corner	CENTER
	}

	LegendDeaths
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					-176
		ypos					30
		wide					120
		tall					24
		font					Default_21
		labelText				"Deaths"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	// What one point is, for the chosen window.
	GraphCaption
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					30
		wide					420
		tall					24
		font					Default_21
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_RIGHT
	}

	GraphFrom
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					4
		wide					200
		tall					24
		font					Default_21
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	BOTTOM_LEFT
	}

	GraphTo
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					4
		wide					200
		tall					24
		font					Default_21
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	BOTTOM_RIGHT
	}

	GraphEmpty
	{
		ControlName				Label
		visible					1
		zpos					5
		xpos					0
		ypos					0
		wide					%50
		tall					40
		font					Default_27
		labelText				"No stats yet"
		textAlignment			center
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			Graph
		pin_corner_to_sibling	CENTER
		pin_to_sibling_corner	CENTER
	}

	// The numbers: four columns from the right edge, two rows.
	StatColumn3
	{
		ControlName				Label
		visible					1
		zpos					0
		xpos					-16
		ypos					-84
		wide					%7
		tall					200
		labelText				""
		pin_to_sibling			Box
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_RIGHT
	}

	StatColumn2
	{
		ControlName				Label
		visible					1
		zpos					0
		xpos					0
		ypos					0
		wide					%7.5
		tall					200
		labelText				""
		pin_to_sibling			StatColumn3
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_LEFT
	}

	StatColumn1
	{
		ControlName				Label
		visible					1
		zpos					0
		xpos					0
		ypos					0
		wide					%7.5
		tall					200
		labelText				""
		pin_to_sibling			StatColumn2
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_LEFT
	}

	StatColumn0
	{
		ControlName				Label
		visible					1
		zpos					0
		xpos					0
		ypos					0
		wide					%10
		tall					200
		labelText				""
		pin_to_sibling			StatColumn1
		pin_corner_to_sibling	TOP_RIGHT
		pin_to_sibling_corner	TOP_LEFT
	}

	KDLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					0
		wide					%10
		tall					26
		font					Default_21
		labelText				"K/D"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn0
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	KDValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-26
		wide					%10
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn0
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	PilotKillsLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					0
		wide					%7.5
		tall					26
		font					Default_21
		labelText				"Pilot Kills"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn1
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	PilotKillsValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-26
		wide					%7.5
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn1
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	DeathsLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					0
		wide					%7.5
		tall					26
		font					Default_21
		labelText				"Deaths"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn2
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	DeathsValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-26
		wide					%7.5
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn2
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	TitanKillsLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					0
		wide					%7
		tall					26
		font					Default_21
		labelText				"Titan Kills"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn3
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	TitanKillsValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-26
		wide					%7
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn3
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	WinsLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-100
		wide					%10
		tall					26
		font					Default_21
		labelText				"Wins"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn0
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	WinsValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-126
		wide					%10
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn0
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	LossesLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-100
		wide					%7.5
		tall					26
		font					Default_21
		labelText				"Losses"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn1
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	LossesValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-126
		wide					%7.5
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn1
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	WinPercentLabel
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-100
		wide					%7.5
		tall					26
		font					Default_21
		labelText				"W/L %"
		textAlignment			west
		fgcolor_override		"240 240 240 128"
		pin_to_sibling			StatColumn2
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	WinPercentValue
	{
		ControlName				Label
		visible					1
		zpos					2
		xpos					0
		ypos					-126
		wide					%7.5
		tall					52
		font					DefaultBold_44
		labelText				"--"
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			StatColumn2
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	// The K/D against your all-time one; script puts it right after the number and colors it.
	KDChange
	{
		ControlName				Label
		visible					0
		zpos					3
		xpos					-80
		ypos					-21
		wide					80
		tall					26
		font					DefaultBold_23
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 255"
		pin_to_sibling			KDValue
		pin_corner_to_sibling	TOP_LEFT
		pin_to_sibling_corner	TOP_LEFT
	}

	// Deaths: line i joins point i-1 to point i. Unpinned: script places them in panel coordinates.
	DeathsLine1
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine2
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine3
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine4
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine5
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine6
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine7
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine8
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine9
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine10
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine11
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine12
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine13
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine14
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine15
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine16
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine17
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine18
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsLine19
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					10
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"224 101 58 255"
	}

	DeathsDot0
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot1
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot2
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot3
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot4
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot5
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot6
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot7
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot8
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot9
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot10
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot11
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot12
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot13
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot14
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot15
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot16
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot17
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot18
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	DeathsDot19
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					11
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	// Kills: line i joins point i-1 to point i. Unpinned: script places them in panel coordinates.
	KillsLine1
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine2
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine3
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine4
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine5
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine6
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine7
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine8
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine9
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine10
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine11
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine12
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine13
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine14
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine15
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine16
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine17
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine18
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsLine19
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					12
		wide					22
		tall					4
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_line"
		drawColor				"31 159 176 255"
	}

	KillsDot0
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot1
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot2
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot3
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot4
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot5
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot6
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot7
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot8
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot9
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot10
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot11
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot12
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot13
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot14
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot15
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot16
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot17
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot18
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	KillsDot19
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					13
		wide					9
		tall					9
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	// The point under the mouse: a line through it, a ringed dot on each series and the point's own numbers.
	HoverGuide
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					5
		wide					1
		tall					172
		visible					0
		scaleImage				1
		image					"vgui/white"
		drawColor				"255 255 255 110"
	}

	HoverDeathsRing
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					14
		wide					19
		tall					19
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"240 240 240 255"
	}

	HoverDeathsDot
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					15
		wide					13
		tall					13
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	HoverKillsRing
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					16
		wide					19
		tall					19
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"240 240 240 255"
	}

	HoverKillsDot
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					17
		wide					13
		tall					13
		visible					0
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	HoverPopup
	{
		ControlName				CNestedPanel
		xpos					0
		ypos					0
		zpos					20
		wide					236
		tall					137
		visible					0
		controlSettingsFile		"resource/ui/menus/panels/revive_stats_hover.res"
	}
}
