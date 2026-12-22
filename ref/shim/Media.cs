// XNA 3.1 Video/VideoPlayer stand-ins with a deterministic clock (the C port uses the same model;
// see NOTES.md "Video clock"). Metadata (duration, size, fps) comes from the game's own video .xnb
// files through FNA's VideoReader; the picture is a solid test colour that encodes the clip and the
// frame number, so frame hashes can be compared between the reference and the port.
using System;
using System.Collections.Generic;
using System.Text;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Content;
using Microsoft.Xna.Framework.Graphics;

namespace DBNTG.Ref.Media
{
	public enum MediaState { Stopped, Playing, Paused }

	public class Video
	{
		public string Name { get; internal set; }
		public TimeSpan Duration { get; internal set; }
		public int Width { get; internal set; }
		public int Height { get; internal set; }
		public float FramesPerSecond { get; internal set; }
		internal uint NameHash;
	}

	public static class RefMedia
	{
		public static Video LoadVideo(ContentManager content, string assetName)
		{
			var v = content.Load<Microsoft.Xna.Framework.Media.Video>(assetName);
			return new Video
			{
				Name = assetName,
				Duration = v.Duration,
				Width = v.Width,
				Height = v.Height,
				FramesPerSecond = v.FramesPerSecond,
				NameHash = Fnv1a32(Encoding.UTF8.GetBytes(assetName)),
			};
		}

		internal static uint Fnv1a32(byte[] data)
		{
			uint h = 2166136261;
			foreach (byte b in data) { h ^= b; h *= 16777619; }
			return h;
		}
	}

	public class VideoPlayer
	{
		internal static readonly List<VideoPlayer> All = new List<VideoPlayer>();
		Video video;
		long ticks;             // game updates since Play() while playing
		Texture2D texture;
		Color[] pixels;

		public VideoPlayer() { All.Add(this); }

		public MediaState State { get; private set; } = MediaState.Stopped;
		public Video Video => video;
		public bool IsLooped { get; set; }

		public TimeSpan PlayPosition => State == MediaState.Stopped
			? TimeSpan.Zero
			: TimeSpan.FromTicks(ticks * TimeSpan.TicksPerSecond / 60);

		public void Play(Video v) { video = v; ticks = 0; State = MediaState.Playing; }
		public void Stop() { ticks = 0; State = MediaState.Stopped; }
		public void Pause() { if (State == MediaState.Playing) State = MediaState.Paused; }
		public void Resume() { if (State == MediaState.Paused) State = MediaState.Playing; }

		// Called once per game update, after the game's own Update.
		internal void Tick()
		{
			if (State != MediaState.Playing) return;
			ticks++;
			if (ticks * 1000 >= (long)video.Duration.TotalMilliseconds * 60)
			{
				ticks = 0;
				State = MediaState.Stopped;
			}
		}

		internal int FrameIndex => (int)(ticks * (double)video.FramesPerSecond / 60.0);

		public Texture2D GetTexture()
		{
			GraphicsDevice gd = RefHarness.Instance.GraphicsDevice;
			if (texture == null || texture.Width != video.Width || texture.Height != video.Height)
			{
				texture?.Dispose();
				texture = new Texture2D(gd, video.Width, video.Height) { Name = "video" };
				pixels = new Color[video.Width * video.Height];
			}
			var c = new Color((byte)(video.NameHash & 0xFF), (byte)((video.NameHash >> 8) & 0xFF),
				(byte)(FrameIndex & 0xFF), (byte)255);
			Array.Fill(pixels, c);
			texture.SetData(pixels);
			return texture;
		}
	}
}
