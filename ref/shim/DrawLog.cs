// Logs every SpriteBatch call the game makes, in one canonical form, so the C port's draw calls can
// be compared with the reference exactly (floats as their bits). ref/patch.py routes the game's
// spriteBatch.Draw/DrawString through here. Line forms (same in the C port, src/drawlog.c):
//   D <texture> <x> <y> <src x,y,w,h|-> <rgba> <rotation> <ox> <oy> <sx> <sy> <effects> <depth>
//   R <texture> <dest x,y,w,h> <src|-> <rgba>
//   S <font> "<text>" <x> <y> <rgba> <rotation> <ox> <oy> <sx> <sy> <effects> <depth>
using System;
using System.Collections.Generic;
using System.Text;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;

namespace DBNTG.Ref
{
	public static class RefDraw
	{
		public static readonly List<string> Frame = new();
		public static bool On;

		static string F(float f) => BitConverter.SingleToInt32Bits(f).ToString("x8");
		static string C(Color c) => c.PackedValue.ToString("x8");
		static string Src(Rectangle? r) => r.HasValue ? $"{r.Value.X},{r.Value.Y},{r.Value.Width},{r.Value.Height}" : "-";
		static string Tex(Texture2D t) => t == null ? "null" : string.IsNullOrEmpty(t.Name) ? "?" : t.Name.Replace(' ', '_');

		static string Font(SpriteFont f)
		{
			object g = RefHarness.Instance?.Game;
			foreach (string name in new[] { "Font", "Font_Large" })
				if (g != null && ReferenceEquals(RefHarness.GameField(g, name), f)) return name;
			return "?";
		}

		static void Add(string s) { if (On) Frame.Add(s); }

		static void D(Texture2D t, Vector2 p, Rectangle? src, Color c, float rot, Vector2 o, Vector2 s, SpriteEffects fx, float depth)
			=> Add($"D {Tex(t)} {F(p.X)} {F(p.Y)} {Src(src)} {C(c)} {F(rot)} {F(o.X)} {F(o.Y)} {F(s.X)} {F(s.Y)} {(int)fx} {F(depth)}");

		public static void Draw(SpriteBatch sb, Texture2D t, Vector2 p, Color c)
		{ D(t, p, null, c, 0, Vector2.Zero, Vector2.One, 0, 0); sb.Draw(t, p, c); }

		public static void Draw(SpriteBatch sb, Texture2D t, Vector2 p, Rectangle? src, Color c)
		{ D(t, p, src, c, 0, Vector2.Zero, Vector2.One, 0, 0); sb.Draw(t, p, src, c); }

		public static void Draw(SpriteBatch sb, Texture2D t, Vector2 p, Rectangle? src, Color c, float rot, Vector2 o, float s, SpriteEffects fx, float depth)
		{ D(t, p, src, c, rot, o, new Vector2(s), fx, depth); sb.Draw(t, p, src, c, rot, o, s, fx, depth); }

		public static void Draw(SpriteBatch sb, Texture2D t, Vector2 p, Rectangle? src, Color c, float rot, Vector2 o, Vector2 s, SpriteEffects fx, float depth)
		{ D(t, p, src, c, rot, o, s, fx, depth); sb.Draw(t, p, src, c, rot, o, s, fx, depth); }

		public static void Draw(SpriteBatch sb, Texture2D t, Rectangle dest, Color c)
		{ Add($"R {Tex(t)} {dest.X},{dest.Y},{dest.Width},{dest.Height} - {C(c)}"); sb.Draw(t, dest, c); }

		public static void Draw(SpriteBatch sb, Texture2D t, Rectangle dest, Rectangle? src, Color c)
		{ Add($"R {Tex(t)} {dest.X},{dest.Y},{dest.Width},{dest.Height} {Src(src)} {C(c)}"); sb.Draw(t, dest, src, c); }

		static void S(SpriteFont f, string text, Vector2 p, Color c, float rot, Vector2 o, Vector2 s, SpriteEffects fx, float depth)
			=> Add($"S {Font(f)} \"{text}\" {F(p.X)} {F(p.Y)} {C(c)} {F(rot)} {F(o.X)} {F(o.Y)} {F(s.X)} {F(s.Y)} {(int)fx} {F(depth)}");

		public static void DrawString(SpriteBatch sb, SpriteFont f, string text, Vector2 p, Color c)
		{ S(f, text, p, c, 0, Vector2.Zero, Vector2.One, 0, 0); sb.DrawString(f, text, p, c); }

		public static void DrawString(SpriteBatch sb, SpriteFont f, string text, Vector2 p, Color c, float rot, Vector2 o, float s, SpriteEffects fx, float depth)
		{ S(f, text, p, c, rot, o, new Vector2(s), fx, depth); sb.DrawString(f, text, p, c, rot, o, s, fx, depth); }

		public static void DrawString(SpriteBatch sb, SpriteFont f, string text, Vector2 p, Color c, float rot, Vector2 o, Vector2 s, SpriteEffects fx, float depth)
		{ S(f, text, p, c, rot, o, s, fx, depth); sb.DrawString(f, text, p, c, rot, o, s, fx, depth); }

		public static ulong Hash()
		{
			ulong h = 14695981039346656037UL;
			foreach (string line in Frame)
			{
				foreach (byte b in Encoding.UTF8.GetBytes(line)) h = (h ^ b) * 1099511628211UL;
				h = (h ^ 10) * 1099511628211UL;
			}
			return h;
		}
	}
}
