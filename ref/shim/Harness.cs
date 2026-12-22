// Reference harness: scripted input, deterministic clocks, per-frame state + draw hashes, shots.
// The C port implements the same route format and the same dump lines (NOTES.md "Lockstep").
//
//   dbntg-ref --game DIR [--test] [--route FILE] [--frames N] [--seed N] [--dump FILE]
//             [--hash-draw] [--shot FRAME FILE]... [--save DIR] [--name PROFILE]
//
// DIR holds the game's Content folder (the unpacked 584E07D1 folder).
// Route lines:  "<frame> <buttons>"  held from that game update on ("-" = nothing held);
//               buttons: A B X Y Start Back LB RB Up Down Left Right LX=<f> LY=<f>;
//               "Off" = the controller is unplugged
//               "msgbox <n>"  answer for the next message box (default 0)
//               "kbd <text>"  answer for the next on-screen keyboard; "kbd @her" types her number
using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Text;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Graphics;
using Microsoft.Xna.Framework.Input;

namespace DBNTG.Ref
{
	public static class RefProgram
	{
		static void Main(string[] args)
		{
			RefHarness.ParseArgs(args);
			using var game = new RefGame();
			game.Content.RootDirectory = Path.Combine(RefHarness.GameDir, "Content");
			if (RefHarness.Test)
			{
				// One update per draw, as fast as the machine goes: the game counts frames, not time.
				game.IsFixedTimeStep = false;
				var gdm = (GraphicsDeviceManager)game.Services.GetService(typeof(IGraphicsDeviceManager));
				gdm.SynchronizeWithVerticalRetrace = false;
			}
			game.Components.Add(new RefHarness(game));
			game.Run();
		}
	}

	// The game, drawn into a 1280x720 target in test runs (the off-screen window can't hold that
	// size on every driver), then copied to the window and read back for hashes and shots.
	public class RefGame : Dont_Be_Nervous_Talking_To_Girls.Game1
	{
		RenderTarget2D target;
		SpriteBatch blit;

		protected override bool BeginDraw()
		{
			if (RefHarness.Test)
			{
				target ??= new RenderTarget2D(GraphicsDevice, 1280, 720);
				GraphicsDevice.SetRenderTarget(target);
			}
			return base.BeginDraw();
		}

		protected override void EndDraw()
		{
			if (RefHarness.Test)
			{
				GraphicsDevice.SetRenderTarget(null);
				RefHarness.AfterDraw(target);
				blit ??= new SpriteBatch(GraphicsDevice);
				blit.Begin(SpriteSortMode.Deferred, BlendState.Opaque);
				blit.Draw(target, GraphicsDevice.Viewport.Bounds, Color.White);
				blit.End();
			}
			base.EndDraw();
		}
	}

	public static class RefInput
	{
		public static GamePadState GetState(PlayerIndex index)
		{
			if (RefHarness.Test)
				return index == PlayerIndex.One ? RefHarness.ScriptedPad : default;
			// Interactive: every controller and the keyboard drive player one.
			if (index != PlayerIndex.One)
				return default;
			Buttons held = 0;
			Vector2 ls = Vector2.Zero;
			for (int i = 0; i < 4; i++)
			{
				var s = GamePad.GetState((PlayerIndex)i);
				if (!s.IsConnected) continue;
				foreach (Buttons b in Enum.GetValues(typeof(Buttons)))
					if (s.IsButtonDown(b)) held |= b;
				if (s.ThumbSticks.Left.LengthSquared() > ls.LengthSquared()) ls = s.ThumbSticks.Left;
			}
			var k = Keyboard.GetState();
			void Map(Keys key, Buttons b) { if (k.IsKeyDown(key)) held |= b; }
			Map(Keys.Enter, Buttons.A); Map(Keys.Space, Buttons.A); Map(Keys.Back, Buttons.B);
			Map(Keys.X, Buttons.X); Map(Keys.Y, Buttons.Y); Map(Keys.Q, Buttons.LeftShoulder);
			Map(Keys.Escape, Buttons.Back); Map(Keys.P, Buttons.Start);
			Map(Keys.Up, Buttons.DPadUp); Map(Keys.Down, Buttons.DPadDown);
			Map(Keys.Left, Buttons.DPadLeft); Map(Keys.Right, Buttons.DPadRight);
			if (k.IsKeyDown(Keys.Left)) ls.X = -1; if (k.IsKeyDown(Keys.Right)) ls.X = 1;
			if (k.IsKeyDown(Keys.Up)) ls.Y = 1; if (k.IsKeyDown(Keys.Down)) ls.Y = -1;
			return new GamePadState(ls, Vector2.Zero, 0f, 0f, held);
		}
	}

	public class RefHarness : DrawableGameComponent
	{
		public static RefHarness Instance;
		public static bool Test;
		public static int Seed = Environment.TickCount;
		public static string GameDir = ".";
		public static string SaveDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "dbntg-ref");
		public static string ProfileName = "Player";
		public static GamePadState ScriptedPad;

		static string routePath, dumpPath;
		static int maxFrames = -1;
		static bool hashDraw;
		static readonly SortedDictionary<int, List<string>> shots = new();
		static readonly List<(int frame, GamePadState pad)> padSteps = new();
		static readonly Queue<int> msgAnswers = new();
		static readonly Queue<string> kbdAnswers = new();
		static readonly List<string> events = new();
		static int frame;
		static StreamWriter dump;
		static string pendingState;

		readonly Game game;
		public Game Game => game;
		public static object GameField(object o, string name) => Field(o, name);
		static StreamWriter drawlog;
		static bool texhash;

		// --texhash: every texture and font sheet as FNA loads it (size, format, levels, FNV-1a of all
		// levels' bytes, 2166136261 start) for tests/texcompare.sh. FNA can't read DXT back: "skip".
		void PrintTexHashes()
		{
			string root = game.Content.RootDirectory;
			var files = new List<string>(Directory.GetFiles(root, "*.xnb", SearchOption.AllDirectories));
			files.Sort(StringComparer.Ordinal);
			foreach (string f in files)
			{
				string asset = Path.GetRelativePath(root, f);
				asset = asset.Substring(0, asset.Length - 4).Replace('\\', '/');
				if (asset.StartsWith("video/")) continue;
				Texture2D tex = null; string kind = "tex";
				try { tex = game.Content.Load<Texture2D>(asset); }
				catch (Exception)
				{
					try
					{
						var font = game.Content.Load<SpriteFont>(asset);
						tex = (Texture2D)typeof(SpriteFont).GetField("textureValue", BindingFlags.NonPublic | BindingFlags.Instance).GetValue(font);
						kind = "font";
					}
					catch (Exception) { }
				}
				if (tex == null) continue;
				string fmt = tex.Format.ToString();
				if (tex.Format == SurfaceFormat.Dxt1 || tex.Format == SurfaceFormat.Dxt3 || tex.Format == SurfaceFormat.Dxt5)
				{
					Console.WriteLine($"texhash {kind} {asset.Replace(' ', '_')} {tex.Width}x{tex.Height} {fmt} levels={tex.LevelCount} hash=skip");
					continue;
				}
				uint h = 2166136261;
				for (int l = 0; l < tex.LevelCount; l++)
				{
					int w = Math.Max(1, tex.Width >> l), hh = Math.Max(1, tex.Height >> l);
					var data = new byte[w * hh * 4];
					tex.GetData(l, null, data, 0, data.Length);
					foreach (byte b in data) { h ^= b; h *= 16777619; }
				}
				Console.WriteLine($"texhash {kind} {asset.Replace(' ', '_')} {tex.Width}x{tex.Height} {fmt} levels={tex.LevelCount} hash={h:x8}");
			}
		}
		public RefHarness(Game game) : base(game) { this.game = game; Instance = this; UpdateOrder = int.MaxValue; DrawOrder = int.MaxValue; }

		public static void ParseArgs(string[] a)
		{
			for (int i = 0; i < a.Length; i++)
			{
				switch (a[i])
				{
					case "--game": GameDir = Path.GetFullPath(a[++i]); break;
					case "--test": Test = true; break;
					case "--route": routePath = a[++i]; Test = true; break;
					case "--frames": maxFrames = int.Parse(a[++i]); break;
					case "--seed": Seed = int.Parse(a[++i]); break;
					case "--dump": dumpPath = a[++i]; break;
					case "--hash-draw": hashDraw = true; break;
					case "--texhash": texhash = true; break;
					case "--drawlog": drawlog = new StreamWriter(a[++i]) { NewLine = "\n" }; break;
					case "--save": SaveDir = a[++i]; break;
					case "--name": ProfileName = a[++i]; break;
					case "--shot":
						int f = int.Parse(a[++i]);
						if (!shots.TryGetValue(f, out var l)) shots[f] = l = new List<string>();
						l.Add(a[++i]);
						break;
					default: throw new ArgumentException("unknown argument " + a[i]);
				}
			}
			if (Test && Array.IndexOf(a, "--seed") < 0) Seed = 1;
			if (routePath != null) LoadRoute(routePath);
			RefDraw.On = true;
			if (dumpPath != null) dump = new StreamWriter(dumpPath) { NewLine = "\n" };
		}

		static void LoadRoute(string path)
		{
			foreach (string raw in File.ReadAllLines(path))
			{
				string line = raw.Split('#')[0].Trim();
				if (line.Length == 0) continue;
				string[] w = line.Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
				if (w[0] == "msgbox") { msgAnswers.Enqueue(int.Parse(w[1])); continue; }
				if (w[0] == "kbd") { kbdAnswers.Enqueue(line.Substring(4)); continue; }
				if (w.Length > 1 && w[1] == "Off") { padSteps.Add((int.Parse(w[0]), default)); continue; }
				Buttons held = 0; Vector2 ls = Vector2.Zero;
				for (int i = 1; i < w.Length; i++)
				{
					string t = w[i];
					if (t == "-") continue;
					if (t.StartsWith("LX=")) { ls.X = float.Parse(t.Substring(3), CultureInfo.InvariantCulture); continue; }
					if (t.StartsWith("LY=")) { ls.Y = float.Parse(t.Substring(3), CultureInfo.InvariantCulture); continue; }
					held |= t switch
					{
						"A" => Buttons.A, "B" => Buttons.B, "X" => Buttons.X, "Y" => Buttons.Y,
						"Start" => Buttons.Start, "Back" => Buttons.Back,
						"LB" => Buttons.LeftShoulder, "RB" => Buttons.RightShoulder,
						"Up" => Buttons.DPadUp, "Down" => Buttons.DPadDown,
						"Left" => Buttons.DPadLeft, "Right" => Buttons.DPadRight,
						_ => throw new FormatException("route: unknown button " + t),
					};
				}
				padSteps.Add((int.Parse(w[0]), new GamePadState(ls, Vector2.Zero, 0f, 0f, held)));
			}
			padSteps.Sort((x, y) => x.frame.CompareTo(y.frame));
		}

		// Sets the scripted pad for game update number f (0-based). Components update after
		// Game1.Update (it calls base.Update last), so Update() below sets the next update's input.
		static void SetPadFor(int f)
		{
			GamePadState s = new GamePadState(Vector2.Zero, Vector2.Zero, 0f, 0f, (Buttons)0);
			foreach (var st in padSteps) { if (st.frame <= f) s = st.pad; else break; }
			ScriptedPad = s;
		}

		public static void Event(string e) { events.Add(e); }

		public static int? AnswerMessageBox(string title, string text, List<string> buttons)
		{
			int n = msgAnswers.Count > 0 ? msgAnswers.Dequeue() : 0;
			Event($"msgbox \"{title}\" -> {n}");
			return n;
		}

		public static string AnswerKeyboard(string title, string description)
		{
			string s = kbdAnswers.Count > 0 ? kbdAnswers.Dequeue() : "";
			if (s == "@her") s = (string)PhoneField("Her_Number");
			Event($"kbd \"{s}\"");
			return s;
		}

		static object PhoneField(string name)
		{
			return Field(Field(Instance.game, "Phone"), name);
		}

		static object Field(object o, string name)
		{
			for (Type t = o.GetType(); t != null; t = t.BaseType)
			{
				var f = t.GetField(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly);
				if (f != null) return f.GetValue(o);
			}
			throw new MissingFieldException(o.GetType().Name, name);
		}

		public override void Initialize() { SetPadFor(0); base.Initialize(); }

		public override void Update(GameTime gameTime)
		{
			if (texhash && frame == 0) PrintTexHashes();
			foreach (var p in Media.VideoPlayer.All) p.Tick();
			Audio.Cue.TickAll();
			pendingState = StateLine();
			frame++;
			SetPadFor(frame);
			if (maxFrames >= 0 && frame >= maxFrames) game.Exit();
		}

		public static void AfterDraw(RenderTarget2D target)
		{
			int f = frame - 1;
			string drawHash = "";
			bool wantShot = shots.TryGetValue(f, out var files);
			if (hashDraw || wantShot)
			{
				int w = target.Width, h = target.Height;
				var px = new Color[w * h];
				target.GetData(px);
				if (hashDraw)
				{
					ulong hsh = 14695981039346656037UL;
					foreach (var c in px) { hsh = (hsh ^ c.PackedValue) * 1099511628211UL; }
					drawHash = " draw=" + hsh.ToString("x16");
				}
				if (wantShot)
					foreach (string file in files) using (var fs = File.Create(file)) target.SaveAsPng(fs, w, h);
			}
			string dl = " dl=" + RefDraw.Hash().ToString("x16");
			if (drawlog != null && pendingState != null)
			{
				drawlog.WriteLine("F " + f);
				foreach (string line in RefDraw.Frame) drawlog.WriteLine(line);
			}
			RefDraw.Frame.Clear();
			if (dump != null && pendingState != null)
			{
				dump.WriteLine(pendingState + dl + drawHash);
				if (events.Count > 0) dump.WriteLine($"{f} events: " + string.Join(" | ", events));
				if (maxFrames >= 0 && frame >= maxFrames) { dump.Flush(); drawlog?.Flush(); }
			}
			events.Clear();
			pendingState = null;
		}

		protected override void Dispose(bool disposing) { dump?.Flush(); drawlog?.Flush(); base.Dispose(disposing); }

		// The state line: a fixed list of the game's fields, in the order the C port prints them.
		static readonly string[] Fields = {
			"State", "TargetState", "Fade", "FadeTarget", "Load_Wait", "Splash_Counter", "Pulse", "Coin",
			"Press_Start", "Music_Is_On", "Signed_In", "DataLoaded", "StorageDeviceSelected", "SaveGameRequested",
			"Primary_Pad", "Back_Pressed", "LB_Pressed", "A_Pressed", "B_Pressed", "X_Pressed", "Y_Pressed",
			"Start_Pressed", "Display_Report_Card", "Flipped", "Can_Play_Level", "Save_Waiting", "Pause",
			"Question_Asked", "Replay_Delay", "Replay_Show", "Video_Number", "Video_Delay", "Ticker_X",
			"Ticker_Speed", "QB_Y", "QB_Target_Y", "Talk_Y", "Talk_Target_Y", "ROT", "Stage_Score", "Wrong",
			"Right_Answer", "Minigame_Answer", "Levels_Completed", "Total_Score", "Level_Complete", "Best_Score",
			"Wrong_Answers", "Track", "Pointer", "Icon", "Phone", "SDG", "Error",
		};
		static readonly Dictionary<string, string[]> SubFields = new() {
			["pointer"] = new[] { "Selected", "Old_Selected", "Card_Y", "Card_Target_Y", "Position" },
			["icon"] = new[] { "Scale", "Scale_Target" },
			["phone"] = new[] { "Active", "Stage", "Counter", "Her_Number", "My_Number" },
			["sdg"] = new[] { "A_Pressed", "B_Pressed", "Is_Zoomed", "Move_Speed", "Image", "Move_Duration",
				"Move_Amount", "Zoom_Timer", "Scale", "Width" },
			["error"] = new[] { "Show", "Requested", "Title", "Text" },
		};

		string StateLine()
		{
			var sb = new StringBuilder();
			sb.Append(frame);
			foreach (string name in Fields)
			{
				sb.Append(' ').Append(name).Append('=');
				Format(sb, Field(game, name));
			}
			var vp = (Media.VideoPlayer)Field(game, "player");
			sb.Append(" video=\"").Append(vp.Video?.Name ?? "").Append('"').Append(',').Append((int)vp.State)
			  .Append(',').Append(vp.PlayPosition.Ticks);
			return sb.ToString();
		}

		static void Format(StringBuilder sb, object v)
		{
			switch (v)
			{
				case null: sb.Append("null"); break;
				case float f: sb.Append(BitConverter.SingleToInt32Bits(f).ToString("x8")); break;
				case bool b: sb.Append(b ? '1' : '0'); break;
				case int i: sb.Append(i); break;
				case string s: sb.Append('"').Append(s).Append('"'); break;
				case Enum e: sb.Append(Convert.ToInt32(e)); break;
				case Vector2 vec: Format(sb, vec.X); sb.Append(','); Format(sb, vec.Y); break;
				case IList list:
					sb.Append('[');
					for (int i = 0; i < list.Count; i++) { if (i > 0) sb.Append(','); Format(sb, list[i]); }
					sb.Append(']');
					break;
				default:
					if (SubFields.TryGetValue(v.GetType().Name, out var names))
					{
						sb.Append('{');
						for (int i = 0; i < names.Length; i++)
						{
							if (i > 0) sb.Append(',');
							Format(sb, Field(v, names[i]));
						}
						sb.Append('}');
					}
					else sb.Append('?').Append(v.GetType().Name);
					break;
			}
		}
	}
}
