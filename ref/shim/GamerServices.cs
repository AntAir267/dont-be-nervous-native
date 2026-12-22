// XNA 3.1 GamerServices stand-ins for the FNA reference build. The Xbox Guide becomes the
// reference harness: sign-in is always one profile, trial mode is off, message boxes and the
// on-screen keyboard are answered from the test route (RefHarness), never on screen.
using System;
using System.Collections.Generic;
using System.Threading;
using Microsoft.Xna.Framework;

namespace Microsoft.Xna.Framework.GamerServices
{
	public enum MessageBoxIcon { None, Error, Warning, Alert }

	public class GamerPrivileges
	{
		public bool AllowPurchaseContent => false;
	}

	public class Gamer
	{
		public string Gamertag { get; internal set; }
		public static SignedInGamerCollection SignedInGamers { get; } = new SignedInGamerCollection();
	}

	public class SignedInGamer : Gamer
	{
		public bool IsSignedInToLive => false;
		public GamerPrivileges Privileges { get; } = new GamerPrivileges();
	}

	public class SignedInGamerCollection
	{
		readonly SignedInGamer profile = new SignedInGamer { Gamertag = DBNTG.Ref.RefHarness.ProfileName };
		public SignedInGamer this[PlayerIndex index] => profile;
	}

	public class GamerServicesComponent : GameComponent
	{
		public GamerServicesComponent(Game game) : base(game) { }
	}

	sealed class DoneResult : IAsyncResult
	{
		public object Value;
		public object AsyncState => null;
		public WaitHandle AsyncWaitHandle => null;
		public bool CompletedSynchronously => true;
		public bool IsCompleted => true;
	}

	public static class Guide
	{
		public static bool IsVisible => false;
		public static bool IsTrialMode => false;

		public static void ShowSignIn(int paneCount, bool onlineOnly) { }
		public static void ShowMarketplace(PlayerIndex player) { }

		public static IAsyncResult BeginShowMessageBox(PlayerIndex player, string title, string text,
			IEnumerable<string> buttons, int focusButton, MessageBoxIcon icon, AsyncCallback callback, object state)
		{
			int? answer = DBNTG.Ref.RefHarness.AnswerMessageBox(title, text, new List<string>(buttons));
			return new DoneResult { Value = answer };
		}

		public static int? EndShowMessageBox(IAsyncResult result) => (int?)((DoneResult)result).Value;

		public static IAsyncResult BeginShowKeyboardInput(PlayerIndex player, string title, string description,
			string defaultText, AsyncCallback callback, object state)
		{
			return new DoneResult { Value = DBNTG.Ref.RefHarness.AnswerKeyboard(title, description) };
		}

		public static string EndShowKeyboardInput(IAsyncResult result) => (string)((DoneResult)result).Value;

		public static IAsyncResult BeginShowStorageDeviceSelector(PlayerIndex player, AsyncCallback callback, object state)
		{
			return new DoneResult { Value = new DBNTG.Ref.Storage.StorageDevice() };
		}

		public static DBNTG.Ref.Storage.StorageDevice EndShowStorageDeviceSelector(IAsyncResult result)
			=> (DBNTG.Ref.Storage.StorageDevice)((DoneResult)result).Value;
	}
}

namespace DBNTG.Ref.Storage
{
	// XNA 3.1's synchronous storage API, backed by a folder (RefHarness.SaveDir).
	public class StorageDevice
	{
		public bool IsConnected => true;
		public StorageContainer OpenContainer(string titleName)
		{
			string path = System.IO.Path.Combine(DBNTG.Ref.RefHarness.SaveDir, titleName);
			System.IO.Directory.CreateDirectory(path);
			return new StorageContainer { Path = path };
		}
	}

	public class StorageContainer : IDisposable
	{
		public string Path { get; internal set; }
		public void Dispose() { }
	}
}
