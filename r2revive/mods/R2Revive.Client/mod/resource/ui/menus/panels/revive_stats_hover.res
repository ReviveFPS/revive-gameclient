resource/ui/menus/panels/revive_stats_hover.res
{
	// R2Revive: the pop-up over the graph of revive_stats.res with the numbers of the point under the mouse. Filled and
	// placed by ui/revive_stats_panel.nut, inside the graph; a new number takes the next row.

	// See-through (80%), so the border is four edges and not a box behind it.
	Back
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					0
		wide					236
		tall					137
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"14 16 20 204"
	}

	EdgeTop
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					1
		wide					236
		tall					1
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"120 128 136 204"
	}

	EdgeBottom
	{
		ControlName				ImagePanel
		xpos					0
		ypos					136
		zpos					1
		wide					236
		tall					1
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"120 128 136 204"
	}

	EdgeLeft
	{
		ControlName				ImagePanel
		xpos					0
		ypos					0
		zpos					1
		wide					1
		tall					137
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"120 128 136 204"
	}

	EdgeRight
	{
		ControlName				ImagePanel
		xpos					235
		ypos					0
		zpos					1
		wide					1
		tall					137
		visible					1
		scaleImage				1
		image					"vgui/white"
		drawColor				"120 128 136 204"
	}

	// What the point is: the map, the minute or how many games; at the right how the game ended.
	Title
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					12
		ypos					6
		wide					164
		tall					22
		font					DefaultBold_17
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 255"
	}

	Result
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					176
		ypos					6
		wide					48
		tall					22
		font					DefaultBold_17
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 255"
	}

	// The rows. The first two are the graph's series and have their dots.
	Mark0
	{
		ControlName				ImagePanel
		xpos					12
		ypos					36
		zpos					3
		wide					8
		tall					8
		visible					1
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"31 159 176 255"
	}

	Label0
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					26
		ypos					30
		wide					100
		tall					20
		font					Default_17
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 170"
	}

	Value0
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					74
		ypos					30
		wide					150
		tall					20
		font					Default_17
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 255"
	}

	Mark1
	{
		ControlName				ImagePanel
		xpos					12
		ypos					56
		zpos					3
		wide					8
		tall					8
		visible					1
		scaleImage				1
		image					"ui/menu/personal_stats/kdratio_graph_dot"
		drawColor				"224 101 58 255"
	}

	Label1
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					26
		ypos					50
		wide					100
		tall					20
		font					Default_17
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 170"
	}

	Value1
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					74
		ypos					50
		wide					150
		tall					20
		font					Default_17
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 255"
	}

	Label2
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					26
		ypos					70
		wide					100
		tall					20
		font					Default_17
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 170"
	}

	Value2
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					74
		ypos					70
		wide					150
		tall					20
		font					Default_17
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 255"
	}

	Label3
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					26
		ypos					90
		wide					100
		tall					20
		font					Default_17
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 170"
	}

	Value3
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					74
		ypos					90
		wide					150
		tall					20
		font					Default_17
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 255"
	}

	Label4
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					26
		ypos					110
		wide					100
		tall					20
		font					Default_17
		labelText				""
		textAlignment			west
		fgcolor_override		"240 240 240 170"
	}

	Value4
	{
		ControlName				Label
		visible					1
		zpos					3
		xpos					74
		ypos					110
		wide					150
		tall					20
		font					Default_17
		labelText				""
		textAlignment			east
		fgcolor_override		"240 240 240 255"
	}
}
