// Builds Revive's kit icons in the style of the stock Titanfall 2 kit icons (rui/pilot_loadout/kit/*_menu) from our
// artwork. Loaded by build-rpak.ps1 through Add-Type; no project file.
//
// A stock kit icon is a 128x128 cell in the "menu" UI image atlas: a translucent blue-grey tile plate
// (alpha ~0x68) that every kit icon shares, a pale glyph (alpha ~0xaf, light blue at the top to near white at
// the bottom) with a soft halo, and salmon red accents (ff614d, alpha ~0xb3). The tile's shape, the cut corners and
// the selection frame come from the loadout button, which draws every icon masked by rui/borders/menu_border_button.
// So an icon carries no shape or border of its own: the plate is taken pixel for pixel from six stock kit icons,
// and only the glyph comes from our artwork.
//
// The artwork (e.g. icons\pilot_hunter_art.png, any size) is a finished tile: an opaque plate with cut corners and
// an edge, a white figure and salmon accents. FromArt lifts the figure and the accents off that plate (per pixel,
// the colour is solved as a blend of white, salmon or both over the plate colour around it, which gives each layer
// its coverage), scales them so the crosshair ring lands on Titan Hunter's (centre (63.5, 61.5), radius 44), and
// draws them in the stock style on the stock plate.

using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class KitIcon
{
	const int Size = 128;

	// x positions of stock kit icons in the menu atlas (all at y = 0): Titan Hunter, Phase Embark, Hover,
	// Wall Hang, Ordnance Expert, Fast Regen.
	static readonly int[] StockKitCells = { 4096, 3968, 7424, 2304, 1664, 2048 };

	// Titan Hunter's crosshair, which a crosshair in the artwork is fitted to.
	const float CX = 63.5f, CY = 61.5f, Ring = 44f;

	// ---------------------------------------------------------------------------------------------------
	// pixel helpers (float RGBA, straight alpha, 0..1)

	static float[] ReadBgra( Bitmap bmp, Rectangle r )
	{
		BitmapData d = bmp.LockBits( r, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb );
		byte[] raw = new byte[ r.Width * r.Height * 4 ];
		for ( int y = 0; y < r.Height; y++ )
			Marshal.Copy( d.Scan0 + y * d.Stride, raw, y * r.Width * 4, r.Width * 4 );
		bmp.UnlockBits( d );

		float[] px = new float[ raw.Length ];
		for ( int i = 0; i < raw.Length; i += 4 )
		{
			px[ i + 0 ] = raw[ i + 2 ] / 255f; // R
			px[ i + 1 ] = raw[ i + 1 ] / 255f; // G
			px[ i + 2 ] = raw[ i + 0 ] / 255f; // B
			px[ i + 3 ] = raw[ i + 3 ] / 255f; // A
		}
		return px;
	}

	static Bitmap WriteBgra( float[] px )
	{
		Bitmap bmp = new Bitmap( Size, Size, PixelFormat.Format32bppArgb );
		BitmapData d = bmp.LockBits( new Rectangle( 0, 0, Size, Size ), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb );
		byte[] raw = new byte[ Size * Size * 4 ];
		for ( int i = 0; i < raw.Length; i += 4 )
		{
			raw[ i + 2 ] = ToByte( px[ i + 0 ] );
			raw[ i + 1 ] = ToByte( px[ i + 1 ] );
			raw[ i + 0 ] = ToByte( px[ i + 2 ] );
			raw[ i + 3 ] = ToByte( px[ i + 3 ] );
		}
		for ( int y = 0; y < Size; y++ )
			Marshal.Copy( raw, y * Size * 4, d.Scan0 + y * d.Stride, Size * 4 );
		bmp.UnlockBits( d );
		return bmp;
	}

	static byte ToByte( float v )
	{
		int i = (int)Math.Round( v * 255f );
		return (byte)( i < 0 ? 0 : ( i > 255 ? 255 : i ) );
	}

	static float[] Blur( float[] src, int radius )
	{
		float[] tmp = new float[ src.Length ];
		float[] dst = new float[ src.Length ];
		for ( int pass = 0; pass < 2; pass++ ) // two box passes per axis ~ a soft gaussian
		{
			float[] input = pass == 0 ? src : dst;
			for ( int y = 0; y < Size; y++ )
				for ( int x = 0; x < Size; x++ )
				{
					float s = 0f;
					for ( int k = -radius; k <= radius; k++ )
						s += input[ y * Size + Math.Min( Size - 1, Math.Max( 0, x + k ) ) ];
					tmp[ y * Size + x ] = s / ( 2 * radius + 1 );
				}
			for ( int y = 0; y < Size; y++ )
				for ( int x = 0; x < Size; x++ )
				{
					float s = 0f;
					for ( int k = -radius; k <= radius; k++ )
						s += tmp[ Math.Min( Size - 1, Math.Max( 0, y + k ) ) * Size + x ];
					dst[ y * Size + x ] = s / ( 2 * radius + 1 );
				}
		}
		return dst;
	}

	// Moves pixel i towards (r, g, b, a) by t, in premultiplied space.
	static void Lerp( float[] px, int i, float r, float g, float b, float a, float t )
	{
		if ( t <= 0f )
			return;
		if ( t > 1f )
			t = 1f;

		float a0 = px[ i + 3 ];
		float pr = px[ i + 0 ] * a0 * ( 1 - t ) + r * a * t;
		float pg = px[ i + 1 ] * a0 * ( 1 - t ) + g * a * t;
		float pb = px[ i + 2 ] * a0 * ( 1 - t ) + b * a * t;
		float pa = a0 * ( 1 - t ) + a * t;
		px[ i + 3 ] = pa;
		if ( pa > 0f )
		{
			px[ i + 0 ] = pr / pa;
			px[ i + 1 ] = pg / pa;
			px[ i + 2 ] = pb / pa;
		}
	}

	// ---------------------------------------------------------------------------------------------------
	// the shared tile plate

	static float[] Plate( Bitmap menuAtlas )
	{
		float[][] cells = new float[ StockKitCells.Length ][];
		for ( int c = 0; c < StockKitCells.Length; c++ )
			cells[ c ] = ReadBgra( menuAtlas, new Rectangle( StockKitCells[ c ], 0, Size, Size ) );

		// Per pixel, the medoid of the six samples (the one closest to all the others): a glyph covers only a
		// few of them at any spot, so the medoid is the bare plate almost everywhere.
		float[] medoid = new float[ Size * Size * 4 ];
		for ( int i = 0; i < medoid.Length; i += 4 )
		{
			int best = 0;
			float bestCost = float.MaxValue;
			for ( int c = 0; c < cells.Length; c++ )
			{
				float cost = 0f;
				for ( int o = 0; o < cells.Length; o++ )
					for ( int k = 0; k < 4; k++ )
						cost += Math.Abs( cells[ c ][ i + k ] - cells[ o ][ i + k ] );
				if ( cost < bestCost )
				{
					bestCost = cost;
					best = c;
				}
			}
			for ( int k = 0; k < 4; k++ )
				medoid[ i + k ] = cells[ best ][ i + k ];
		}

		// The plate itself is a smooth gradient inside a 1 px frame. Where several stock glyphs (and their glows)
		// overlap, mostly the middle, the medoid is still glyph, so the interior is replaced by a cubic surface
		// fitted per channel to the interior pixels that are bare plate (alpha at most 0x70). The outer 3 px
		// (with the frame) are kept as they are.
		const int Edge = 3;
		const float PlateMaxAlpha = 0x70 / 255f;
		float[] plate = (float[])medoid.Clone();
		for ( int k = 0; k < 4; k++ )
		{
			double[,] ata = new double[ 10, 10 ];
			double[] atb = new double[ 10 ];
			for ( int y = Edge; y < Size - Edge; y++ )
				for ( int x = Edge; x < Size - Edge; x++ )
				{
					int i = ( y * Size + x ) * 4;
					if ( medoid[ i + 3 ] > PlateMaxAlpha )
						continue;
					double[] f = CubicTerms( x, y );
					for ( int a = 0; a < 10; a++ )
					{
						atb[ a ] += f[ a ] * medoid[ i + k ];
						for ( int b = 0; b < 10; b++ )
							ata[ a, b ] += f[ a ] * f[ b ];
					}
				}
			double[] c = Solve( ata, atb );
			for ( int y = Edge; y < Size - Edge; y++ )
				for ( int x = Edge; x < Size - Edge; x++ )
				{
					double[] f = CubicTerms( x, y );
					double v = 0;
					for ( int a = 0; a < 10; a++ )
						v += c[ a ] * f[ a ];
					plate[ ( y * Size + x ) * 4 + k ] = (float)v;
				}
		}
		return plate;
	}

	static double[] CubicTerms( int x, int y )
	{
		double u = x / 127.0 - 0.5, v = y / 127.0 - 0.5;
		return new double[] { 1, u, v, u * u, u * v, v * v, u * u * u, u * u * v, u * v * v, v * v * v };
	}

	// Gaussian elimination with partial pivoting (the 10x10 normal equations above).
	static double[] Solve( double[,] m, double[] rhs )
	{
		int n = rhs.Length;
		double[,] a = (double[,])m.Clone();
		double[] b = (double[])rhs.Clone();
		for ( int col = 0; col < n; col++ )
		{
			int piv = col;
			for ( int r = col + 1; r < n; r++ )
				if ( Math.Abs( a[ r, col ] ) > Math.Abs( a[ piv, col ] ) )
					piv = r;
			for ( int cc = 0; cc < n; cc++ )
			{
				double t = a[ col, cc ];
				a[ col, cc ] = a[ piv, cc ];
				a[ piv, cc ] = t;
			}
			double tb = b[ col ];
			b[ col ] = b[ piv ];
			b[ piv ] = tb;
			for ( int r = col + 1; r < n; r++ )
			{
				double f = a[ r, col ] / a[ col, col ];
				for ( int cc = col; cc < n; cc++ )
					a[ r, cc ] -= f * a[ col, cc ];
				b[ r ] -= f * b[ col ];
			}
		}
		double[] x = new double[ n ];
		for ( int r = n - 1; r >= 0; r-- )
		{
			double s = b[ r ];
			for ( int cc = r + 1; cc < n; cc++ )
				s -= a[ r, cc ] * x[ cc ];
			x[ r ] = s / a[ r, r ];
		}
		return x;
	}

	// ---------------------------------------------------------------------------------------------------
	// layers from artwork

	// Coverage of the artwork's white figure and its salmon accents, at the artwork's size, plus the colours found.
	class ArtLayers
	{
		public int W, H;
		public float[] Figure; // white
		public float[] Accent; // salmon, over the figure where both show
		public float[] White = new float[ 3 ], Red = new float[ 3 ];
	}

	static float Dist2( float[] a, float r, float g, float b )
	{
		float dr = a[ 0 ] - r, dg = a[ 1 ] - g, db = a[ 2 ] - b;
		return dr * dr + dg * dg + db * db;
	}

	static ArtLayers Separate( Bitmap art )
	{
		int w = art.Width, h = art.Height;
		float[] px = ReadBgra( art, new Rectangle( 0, 0, w, h ) );
		ArtLayers L = new ArtLayers { W = w, H = h, Figure = new float[ w * h ], Accent = new float[ w * h ] };

		// The tile's own edge and cut corners are not glyph: only pixels well inside the opaque plate count.
		int margin = Math.Max( 4, Math.Min( w, h ) / 70 );
		Func<int, int, bool> opaque = ( x, y ) => x >= 0 && y >= 0 && x < w && y < h && px[ ( y * w + x ) * 4 + 3 ] > 0.9f;
		bool[] inside = new bool[ w * h ];
		for ( int y = 0; y < h; y++ )
			for ( int x = 0; x < w; x++ )
				inside[ y * w + x ] = opaque( x, y ) && opaque( x - margin, y ) && opaque( x + margin, y ) && opaque( x, y - margin ) &&
									  opaque( x, y + margin ) && opaque( x - margin, y - margin ) && opaque( x + margin, y + margin ) &&
									  opaque( x - margin, y + margin ) && opaque( x + margin, y - margin );

		// The two glyph colours: the mean of clearly white and clearly salmon pixels.
		double[] ws = new double[ 4 ], rs = new double[ 4 ];
		for ( int p = 0; p < w * h; p++ )
		{
			if ( !inside[ p ] )
				continue;
			float r = px[ p * 4 ], g = px[ p * 4 + 1 ], b = px[ p * 4 + 2 ];
			if ( Math.Min( r, Math.Min( g, b ) ) > 0.92f )
			{
				ws[ 0 ] += r; ws[ 1 ] += g; ws[ 2 ] += b; ws[ 3 ]++;
			}
			else if ( r > 0.9f && g < 0.5f && b < 0.45f )
			{
				rs[ 0 ] += r; rs[ 1 ] += g; rs[ 2 ] += b; rs[ 3 ]++;
			}
		}
		for ( int k = 0; k < 3; k++ )
		{
			L.White[ k ] = (float)( ws[ k ] / Math.Max( 1, ws[ 3 ] ) );
			L.Red[ k ] = (float)( rs[ k ] / Math.Max( 1, rs[ 3 ] ) );
		}

		// The plate colour around each pixel: per grid cell, the mean of pixels that are clearly plate (far from
		// both glyph colours and bluish); empty cells take their neighbours' values; then bilinear.
		int cell = Math.Max( 8, Math.Min( w, h ) / 48 );
		int gw = ( w + cell - 1 ) / cell, gh = ( h + cell - 1 ) / cell;
		double[] sum = new double[ gw * gh * 3 ];
		int[] count = new int[ gw * gh ];
		for ( int y = 0; y < h; y++ )
			for ( int x = 0; x < w; x++ )
			{
				int p = y * w + x;
				if ( !inside[ p ] )
					continue;
				float r = px[ p * 4 ], g = px[ p * 4 + 1 ], b = px[ p * 4 + 2 ];
				float[] c = { r, g, b };
				bool plate = b >= r && Dist2( c, L.White[ 0 ], L.White[ 1 ], L.White[ 2 ] ) > 0.25f &&
							 Dist2( c, L.Red[ 0 ], L.Red[ 1 ], L.Red[ 2 ] ) > 0.25f;
				if ( !plate )
					continue;
				int q = ( y / cell ) * gw + x / cell;
				sum[ q * 3 ] += r; sum[ q * 3 + 1 ] += g; sum[ q * 3 + 2 ] += b;
				count[ q ]++;
			}
		float[] grid = new float[ gw * gh * 3 ];
		bool[] known = new bool[ gw * gh ];
		for ( int q = 0; q < gw * gh; q++ )
			if ( count[ q ] > cell ) // a few stray pixels are not enough
			{
				known[ q ] = true;
				for ( int k = 0; k < 3; k++ )
					grid[ q * 3 + k ] = (float)( sum[ q * 3 + k ] / count[ q ] );
			}
		for ( bool changed = true; changed; )
		{
			changed = false;
			bool[] next = (bool[])known.Clone();
			for ( int gy = 0; gy < gh; gy++ )
				for ( int gx = 0; gx < gw; gx++ )
				{
					int q = gy * gw + gx;
					if ( known[ q ] )
						continue;
					float[] acc = new float[ 3 ];
					int n = 0;
					for ( int dy = -1; dy <= 1; dy++ )
						for ( int dx = -1; dx <= 1; dx++ )
						{
							int nx = gx + dx, ny = gy + dy;
							if ( nx < 0 || ny < 0 || nx >= gw || ny >= gh || !known[ ny * gw + nx ] )
								continue;
							for ( int k = 0; k < 3; k++ )
								acc[ k ] += grid[ ( ny * gw + nx ) * 3 + k ];
							n++;
						}
					if ( n == 0 )
						continue;
					for ( int k = 0; k < 3; k++ )
						grid[ q * 3 + k ] = acc[ k ] / n;
					next[ q ] = true;
					changed = true;
				}
			known = next;
		}

		// Per pixel: the best of three blends (white over plate, salmon over plate, salmon over white).
		float[] P = new float[ 3 ];
		for ( int y = 0; y < h; y++ )
			for ( int x = 0; x < w; x++ )
			{
				int p = y * w + x;
				if ( !inside[ p ] )
					continue;

				float fx = Math.Min( gw - 1f, Math.Max( 0f, ( x + 0.5f ) / cell - 0.5f ) );
				float fy = Math.Min( gh - 1f, Math.Max( 0f, ( y + 0.5f ) / cell - 0.5f ) );
				int x0 = (int)fx, y0 = (int)fy, x1 = Math.Min( gw - 1, x0 + 1 ), y1 = Math.Min( gh - 1, y0 + 1 );
				float tx = fx - x0, ty = fy - y0;
				for ( int k = 0; k < 3; k++ )
				{
					float top = grid[ ( y0 * gw + x0 ) * 3 + k ] * ( 1 - tx ) + grid[ ( y0 * gw + x1 ) * 3 + k ] * tx;
					float bottom = grid[ ( y1 * gw + x0 ) * 3 + k ] * ( 1 - tx ) + grid[ ( y1 * gw + x1 ) * 3 + k ] * tx;
					P[ k ] = top * ( 1 - ty ) + bottom * ty;
				}
				float[] C = { px[ p * 4 ], px[ p * 4 + 1 ], px[ p * 4 + 2 ] };

				float bestErr = float.MaxValue, fig = 0f, acc2 = 0f;
				// blend from a to b: t along the line, and how far C is from it
				Func<float[], float[], float[]> fit = ( a, b ) =>
				{
					float dd = 0f, dc = 0f;
					for ( int k = 0; k < 3; k++ )
					{
						float d = b[ k ] - a[ k ];
						dd += d * d;
						dc += d * ( C[ k ] - a[ k ] );
					}
					float t = dd > 1e-6f ? Math.Min( 1f, Math.Max( 0f, dc / dd ) ) : 0f;
					float e = 0f;
					for ( int k = 0; k < 3; k++ )
					{
						float m = a[ k ] + ( b[ k ] - a[ k ] ) * t - C[ k ];
						e += m * m;
					}
					return new float[] { t, e };
				};
				float[] r1 = fit( P, L.White );
				float[] r2 = fit( P, L.Red );
				float[] r3 = fit( L.White, L.Red );
				if ( r1[ 1 ] < bestErr ) { bestErr = r1[ 1 ]; fig = r1[ 0 ]; acc2 = 0f; }
				if ( r2[ 1 ] < bestErr ) { bestErr = r2[ 1 ]; fig = 0f; acc2 = r2[ 0 ]; }
				if ( r3[ 1 ] < bestErr ) { bestErr = r3[ 1 ]; fig = 1f; acc2 = r3[ 0 ]; }
				L.Figure[ p ] = fig < 0.03f ? 0f : fig;
				L.Accent[ p ] = acc2 < 0.03f ? 0f : acc2;
			}
		return L;
	}

	// Scales one part of the figure (the shape connected to the seed pixel, with its soft edge) towards an anchor
	// point, e.g. a smaller head drawn towards the neck. Art coordinates.
	static void ShrinkPart( ArtLayers L, int seedX, int seedY, float ax, float ay, float factor )
	{
		int w = L.W, h = L.H;
		float[] orig = (float[])L.Figure.Clone();
		bool[] part = new bool[ w * h ];
		Queue<int> queue = new Queue<int>();
		int seed = seedY * w + seedX;
		if ( orig[ seed ] <= 0.5f )
			throw new ArgumentException( "the seed pixel is not on the figure" );
		part[ seed ] = true;
		queue.Enqueue( seed );
		while ( queue.Count > 0 )
		{
			int p = queue.Dequeue();
			int x = p % w, y = p / w;
			int[] next = { x > 0 ? p - 1 : -1, x < w - 1 ? p + 1 : -1, y > 0 ? p - w : -1, y < h - 1 ? p + w : -1 };
			foreach ( int q in next )
				if ( q >= 0 && !part[ q ] && orig[ q ] > 0.5f )
				{
					part[ q ] = true;
					queue.Enqueue( q );
				}
		}
		for ( int grow = 0; grow < 2; grow++ ) // the anti-aliased rim
		{
			bool[] bigger = (bool[])part.Clone();
			for ( int y = 1; y < h - 1; y++ )
				for ( int x = 1; x < w - 1; x++ )
				{
					int p = y * w + x;
					if ( !part[ p ] && orig[ p ] > 0f && ( part[ p - 1 ] || part[ p + 1 ] || part[ p - w ] || part[ p + w ] ) )
						bigger[ p ] = true;
				}
			part = bigger;
		}

		int bx0 = w, by0 = h, bx1 = 0, by1 = 0;
		for ( int p = 0; p < w * h; p++ )
			if ( part[ p ] )
			{
				L.Figure[ p ] = 0f;
				bx0 = Math.Min( bx0, p % w ); bx1 = Math.Max( bx1, p % w );
				by0 = Math.Min( by0, p / w ); by1 = Math.Max( by1, p / w );
			}

		Func<int, int, float> src = ( xi, yi ) =>
			xi < 0 || yi < 0 || xi >= w || yi >= h || !part[ yi * w + xi ] ? 0f : orig[ yi * w + xi ];
		int dx0 = (int)Math.Floor( ax + ( bx0 - ax ) * factor ) - 1, dx1 = (int)Math.Ceiling( ax + ( bx1 + 1 - ax ) * factor ) + 1;
		int dy0 = (int)Math.Floor( ay + ( by0 - ay ) * factor ) - 1, dy1 = (int)Math.Ceiling( ay + ( by1 + 1 - ay ) * factor ) + 1;
		for ( int y = Math.Max( 0, dy0 ); y <= Math.Min( h - 1, dy1 ); y++ )
			for ( int x = Math.Max( 0, dx0 ); x <= Math.Min( w - 1, dx1 ); x++ )
			{
				float sx = ax + ( x + 0.5f - ax ) / factor - 0.5f, sy = ay + ( y + 0.5f - ay ) / factor - 0.5f;
				int x0 = (int)Math.Floor( sx ), y0 = (int)Math.Floor( sy );
				float tx = sx - x0, ty = sy - y0;
				float v = ( src( x0, y0 ) * ( 1 - tx ) + src( x0 + 1, y0 ) * tx ) * ( 1 - ty ) +
						  ( src( x0, y0 + 1 ) * ( 1 - tx ) + src( x0 + 1, y0 + 1 ) * tx ) * ty;
				int p = y * w + x;
				L.Figure[ p ] = Math.Max( L.Figure[ p ], v );
			}
	}

	// Centre and radius of the accent ring: a circle fitted (least squares) to accent pixels away from the cross
	// lines and the centre dot.
	static void FitRing( ArtLayers L, out float cx, out float cy, out float radius )
	{
		double sx = 0, sy = 0, sw = 0;
		for ( int y = 0; y < L.H; y++ )
			for ( int x = 0; x < L.W; x++ )
			{
				float a = L.Accent[ y * L.W + x ];
				sx += a * x; sy += a * y; sw += a;
			}
		double mx = sx / sw, my = sy / sw;
		double band = Math.Min( L.W, L.H ) * 0.06; // the cross lines' half width and then some
		double inner = Math.Min( L.W, L.H ) * 0.2; // the centre dot

		// Kasa fit: x^2 + y^2 + D x + E y + F = 0
		double[,] m = new double[ 3, 3 ];
		double[] v = new double[ 3 ];
		for ( int y = 0; y < L.H; y++ )
			for ( int x = 0; x < L.W; x++ )
			{
				float a = L.Accent[ y * L.W + x ];
				if ( a < 0.5f || Math.Abs( x - mx ) < band || Math.Abs( y - my ) < band )
					continue;
				if ( ( x - mx ) * ( x - mx ) + ( y - my ) * ( y - my ) < inner * inner )
					continue;
				double[] f = { x, y, 1 };
				double rhs = -( (double)x * x + (double)y * y );
				for ( int i = 0; i < 3; i++ )
				{
					v[ i ] += f[ i ] * rhs * a;
					for ( int j = 0; j < 3; j++ )
						m[ i, j ] += f[ i ] * f[ j ] * a;
				}
			}
		double[] s = Solve( m, v );
		cx = (float)( -s[ 0 ] / 2 );
		cy = (float)( -s[ 1 ] / 2 );
		radius = (float)Math.Sqrt( cx * cx + cy * cy - s[ 2 ] );
	}

	// A layer resampled to 128x128: each output pixel averages 8x8 bilinear samples of the layer under it.
	static float[] Resample( float[] layer, int w, int h, float acx, float acy, float scale )
	{
		const int N = 8;
		float[] outp = new float[ Size * Size ];
		Func<float, float, float> at = ( x, y ) =>
		{
			x -= 0.5f;
			y -= 0.5f;
			int x0 = (int)Math.Floor( x ), y0 = (int)Math.Floor( y );
			float tx = x - x0, ty = y - y0;
			Func<int, int, float> v = ( xi, yi ) => xi < 0 || yi < 0 || xi >= w || yi >= h ? 0f : layer[ yi * w + xi ];
			return ( v( x0, y0 ) * ( 1 - tx ) + v( x0 + 1, y0 ) * tx ) * ( 1 - ty ) + ( v( x0, y0 + 1 ) * ( 1 - tx ) + v( x0 + 1, y0 + 1 ) * tx ) * ty;
		};
		for ( int Y = 0; Y < Size; Y++ )
			for ( int X = 0; X < Size; X++ )
			{
				float s = 0f;
				for ( int j = 0; j < N; j++ )
					for ( int i = 0; i < N; i++ )
					{
						float ox = X + ( i + 0.5f ) / N, oy = Y + ( j + 0.5f ) / N; // output-space point
						s += at( acx + ( ox - CX ) / scale, acy + ( oy - CY ) / scale );
					}
				outp[ Y * Size + X ] = s / ( N * N );
			}
		return outp;
	}

	// Builds a 128x128 kit icon from artwork: the stock plate with the artwork's figure and accents in the stock style.
	// fitRing: scale the art so its crosshair ring lands on Titan Hunter's; otherwise the whole artwork fills the cell.
	public static void FromArt( string menuAtlasPath, string artPng, string outPng )
	{
		FromArt( menuAtlasPath, artPng, outPng, true );
	}

	public static void FromArt( string menuAtlasPath, string artPng, string outPng, bool fitRing )
	{
		FromArt( menuAtlasPath, artPng, outPng, fitRing, -1, -1, 0f, 0f, 1f );
	}

	// shrinkSeed*, shrinkAnchor*, shrinkFactor: ShrinkPart on the figure before anything else (seed -1: none).
	public static void FromArt( string menuAtlasPath, string artPng, string outPng, bool fitRing, int shrinkSeedX, int shrinkSeedY,
		float shrinkAnchorX, float shrinkAnchorY, float shrinkFactor )
	{
		float[] px;
		using ( Bitmap atlas = new Bitmap( menuAtlasPath ) )
			px = Plate( atlas );

		ArtLayers L;
		using ( Bitmap art = new Bitmap( artPng ) )
			L = Separate( art );
		if ( shrinkSeedX >= 0 && shrinkFactor != 1f )
			ShrinkPart( L, shrinkSeedX, shrinkSeedY, shrinkAnchorX, shrinkAnchorY, shrinkFactor );

		float acx, acy, ar;
		FitRing( L, out acx, out acy, out ar );
		float scale = Ring / ar;
		float mapX = acx, mapY = acy; // the art point that lands on (CX, CY)
		if ( !fitRing )
		{
			scale = (float)Size / Math.Max( L.W, L.H );
			mapX = L.W / 2f + ( CX - Size / 2f ) / scale;
			mapY = L.H / 2f + ( CY - Size / 2f ) / scale;
		}

		// The centre dot is the accent inside the ring's inner third; the rest is the ring and its cross lines.
		float[] dotArt = new float[ L.W * L.H ];
		float[] crossArt = new float[ L.W * L.H ];
		float dotR = ar * 0.33f;
		for ( int y = 0; y < L.H; y++ )
			for ( int x = 0; x < L.W; x++ )
			{
				int p = y * L.W + x;
				bool centre = ( x - acx ) * ( x - acx ) + ( y - acy ) * ( y - acy ) < dotR * dotR;
				( centre ? dotArt : crossArt )[ p ] = L.Accent[ p ];
			}

		float[] figure = Resample( L.Figure, L.W, L.H, mapX, mapY, scale );
		float[] cross = Resample( crossArt, L.W, L.H, mapX, mapY, scale );
		float[] dot = Resample( dotArt, L.W, L.H, mapX, mapY, scale );
		float[] glow = Blur( figure, 2 );

		for ( int y = 0; y < Size; y++ )
			for ( int x = 0; x < Size; x++ )
			{
				int p = y * Size + x;
				int i = p * 4;

				// soft halo around the figure, as on the stock icons
				Lerp( px, i, 0.62f, 0.78f, 1.0f, 0.50f, 0.35f * glow[ p ] * ( 1f - figure[ p ] ) );

				// figure: light blue at the top to near white at the bottom, alpha 0xaf
				float t = Math.Min( 1f, Math.Max( 0f, ( y - 22f ) / 100f ) );
				float gr = ( 0xbc + ( 0xec - 0xbc ) * t ) / 255f;
				float gg = ( 0xde + ( 0xff - 0xde ) * t ) / 255f;
				Lerp( px, i, gr, gg, 1.0f, 0xaf / 255f, figure[ p ] );

				// crosshair: full red over the plate, half blended (peach) over the figure, as on Titan Hunter
				float k = 1f - 0.5f * figure[ p ];
				float cr = px[ i + 0 ] + ( 1.0f - px[ i + 0 ] ) * k;
				float cg = px[ i + 1 ] + ( 0x61 / 255f - px[ i + 1 ] ) * k;
				float cb = px[ i + 2 ] + ( 0x4d / 255f - px[ i + 2 ] ) * k;
				Lerp( px, i, cr, cg, cb, Math.Max( px[ i + 3 ], 0xb3 / 255f ), cross[ p ] );

				// centre dot, a little lighter so it reads on the chest
				Lerp( px, i, 1.0f, 0x6e / 255f, 0x5c / 255f, 0xb8 / 255f, dot[ p ] );
			}

		using ( Bitmap outBmp = WriteBgra( px ) )
			outBmp.Save( outPng, ImageFormat.Png );
	}

	// Side by side at `scale`, each on a flat background: for looking at icons.
	public static void Compare( string[] pngs, string outPng, int scale, int r, int g, int b )
	{
		int cellPx = Size * scale, gap = 16;
		using ( Bitmap bmp = new Bitmap( pngs.Length * ( cellPx + gap ) + gap, cellPx + 2 * gap, PixelFormat.Format32bppArgb ) )
		using ( Graphics gr = Graphics.FromImage( bmp ) )
		{
			gr.Clear( Color.FromArgb( 255, r, g, b ) );
			gr.InterpolationMode = InterpolationMode.HighQualityBicubic;
			gr.PixelOffsetMode = PixelOffsetMode.HighQuality;
			for ( int n = 0; n < pngs.Length; n++ )
				using ( Bitmap icon = new Bitmap( pngs[ n ] ) )
					gr.DrawImage( icon, new Rectangle( gap + n * ( cellPx + gap ), gap, cellPx, cellPx ) );
			bmp.Save( outPng, ImageFormat.Png );
		}
	}

	// A 128x128 cell of an atlas, saved as a PNG (to compare with a stock icon).
	public static void Cell( string atlasPath, int x, int y, string outPng )
	{
		using ( Bitmap atlas = new Bitmap( atlasPath ) )
		using ( Bitmap cell = atlas.Clone( new Rectangle( x, y, Size, Size ), PixelFormat.Format32bppArgb ) )
			cell.Save( outPng, ImageFormat.Png );
	}
}
