// XNA 3.1 XACT stand-ins: no sound; every cue call is logged per frame so the reference and the
// port can be compared event for event. Cue lengths come from the game's own banks: this game's
// sound bank has six simple sounds, one wave each, no loops [verified 2026-11-18: bank dump in
// NOTES.md], so a cue stops when its wave ends (the game's Play_Music then restarts the music).
// Clock model (same in the C port): a playing cue advances 1/60 s per game update, after the
// game's own Update; it stops on the update where ticks * rate >= samples * 60.
using System;
using System.Collections.Generic;
using System.IO;

namespace DBNTG.Ref.Audio
{
	public enum AudioStopOptions { AsAuthored, Immediate }

	static class Banks
	{
		public static string Path(string p) => System.IO.Path.Combine(RefHarness.GameDir, p.Replace('\\', '/'));
		public static uint BE32(byte[] d, int o) => (uint)(d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3]);
		public static int BE16(byte[] d, int o) => d[o] << 8 | d[o + 1];
	}

	public class AudioEngine
	{
		public AudioEngine(string settingsFile) { }
		public void Update() { }
	}

	public class WaveBank
	{
		internal static long[] Samples = Array.Empty<long>();
		internal static int[] Rate = Array.Empty<int>();

		public WaveBank(AudioEngine engine, string path)
		{
			byte[] d = File.ReadAllBytes(Banks.Path(path));
			int bankData = (int)Banks.BE32(d, 12), entries = (int)Banks.BE32(d, 20);
			int count = (int)Banks.BE32(d, bankData + 4), size = (int)Banks.BE32(d, bankData + 72);
			Samples = new long[count];
			Rate = new int[count];
			for (int i = 0; i < count; i++)
			{
				int e = entries + i * size;
				Samples[i] = Banks.BE32(d, e) >> 4;
				Rate[i] = (int)((Banks.BE32(d, e + 4) >> 5) & 0x3FFFF);
			}
		}
	}

	public class SoundBank
	{
		internal static readonly Dictionary<string, int> CueWave = new();

		public SoundBank(AudioEngine engine, string path)
		{
			byte[] d = File.ReadAllBytes(Banks.Path(path));
			int simple = Banks.BE16(d, 0x13);
			int offsets = 0x22;
			int cueSimple = (int)Banks.BE32(d, offsets), cueNames = (int)Banks.BE32(d, offsets + 8);
			int name = cueNames;
			for (int i = 0; i < simple; i++)
			{
				int sound = (int)Banks.BE32(d, cueSimple + i * 5 + 1);
				int end = Array.IndexOf(d, (byte)0, name);
				CueWave[System.Text.Encoding.ASCII.GetString(d, name, end - name)] = Banks.BE16(d, sound + 9);
				name = end + 1;
			}
		}

		public Cue GetCue(string name) => new Cue(name);
		public void PlayCue(string name) { RefHarness.Event("cue " + name); }
	}

	public class Cue
	{
		internal static readonly List<Cue> Playing = new();
		readonly string name;
		long ticks;
		internal Cue(string name) { this.name = name; }
		public bool IsPlaying { get; private set; }
		public bool IsPaused { get; private set; }

		public void Play()
		{
			IsPlaying = true; IsPaused = false; ticks = 0;
			Playing.Add(this);
			RefHarness.Event("play " + name);
		}

		public void Stop(AudioStopOptions options)
		{
			IsPlaying = false; IsPaused = false;
			Playing.Remove(this);
			RefHarness.Event("stop " + name);
		}

		// XACT keeps a paused cue in the playing state with a paused flag on top, so IsPlaying stays
		// true while paused (FNA/FACT: FACT_STATE_PLAYING | FACT_STATE_PAUSED) [verified: FAudio source].
		public void Pause() { if (IsPlaying && !IsPaused) { IsPaused = true; RefHarness.Event("pause " + name); } }
		public void Resume() { if (IsPaused) { IsPaused = false; RefHarness.Event("resume " + name); } }

		internal static void TickAll()
		{
			for (int i = Playing.Count - 1; i >= 0; i--)
			{
				Cue c = Playing[i];
				if (c.IsPaused) continue;
				c.ticks++;
				int w = SoundBank.CueWave.TryGetValue(c.name, out int wi) ? wi : -1;
				if (w < 0 || w >= WaveBank.Samples.Length) continue;
				if (c.ticks * WaveBank.Rate[w] >= WaveBank.Samples[w] * 60)
				{
					c.IsPlaying = false;
					Playing.RemoveAt(i);
					RefHarness.Event("end " + c.name);
				}
			}
		}
	}
}
