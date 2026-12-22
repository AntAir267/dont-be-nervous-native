# Turns the ILSpy output of the player's own game program into the FNA reference build's source.
# Usage: python3 -I ref/patch.py DECOMP_DIR OUT_DIR
# Only textual edits that swap Xbox-only XNA 3.1 APIs for the ref/shim stand-ins; the game's
# logic is not touched. No game code lives in this file.
import os, re, sys, shutil

src, out = sys.argv[1], sys.argv[2]
game_dir = os.path.join(src, 'Dont_Be_Nervous_Talking_To_Girls')
if os.path.isdir(out):
    shutil.rmtree(out)
os.makedirs(out)

EDITS = [
    ('using Microsoft.Xna.Framework.Storage;', 'using DBNTG.Ref.Storage;'),
    ('using Microsoft.Xna.Framework.Media;', 'using DBNTG.Ref.Media;'),
    ('using Microsoft.Xna.Framework.Audio;', 'using DBNTG.Ref.Audio;'),
    ('((Game)this).Content.Load<Video>(', 'RefMedia.LoadVideo(((Game)this).Content, '),
    ('GamePad.GetState(', 'DBNTG.Ref.RefInput.GetState('),
    ('new Random()', 'new Random(DBNTG.Ref.RefHarness.Seed)'),
    ('(Nullable)null', '(Rectangle?)null'),
    # ILSpy writes base.X() calls as ((Game)this).X() when the XNA assemblies aren't at hand.
    ('((Game)this).Initialize();', 'base.Initialize();'),
    ('((Game)this).Update(gameTime);', 'base.Update(gameTime);'),
    ('((Game)this).Draw(gameTime);', 'base.Draw(gameTime);'),
    # XNA 3.1's SpriteBatch.Begin() blended non-premultiplied (SpriteBlendMode.AlphaBlend) and its
    # content isn't premultiplied; XNA 4.0/FNA's Begin() assumes premultiplied alpha.
    ('spriteBatch.Begin();', 'spriteBatch.Begin(SpriteSortMode.Deferred, BlendState.NonPremultiplied);'),
    # Every draw call goes through the draw log (ref/shim/DrawLog.cs).
    ('spriteBatch.Draw(', 'DBNTG.Ref.RefDraw.Draw(spriteBatch, '),
    ('spriteBatch.DrawString(', 'DBNTG.Ref.RefDraw.DrawString(spriteBatch, '),
]
counts = {e[0]: 0 for e in EDITS}
for name in sorted(os.listdir(game_dir)):
    if not name.endswith('.cs'):
        continue
    text = open(os.path.join(game_dir, name), encoding='utf-8').read()
    for old, new in EDITS:
        counts[old] += text.count(old)
        text = text.replace(old, new)
    # Files that use the shims' namespaces need them even when ILSpy didn't emit the using.
    text = re.sub(r'^(namespace [^;]+;)', 'using DBNTG.Ref.Media;\nusing DBNTG.Ref.Audio;\n\\1',
                  text, count=1, flags=re.M) if 'Video' in text and 'using DBNTG.Ref.Media;' not in text else text
    open(os.path.join(out, name), 'w', encoding='utf-8').write(text)
for old, n in counts.items():
    print(f'{n:4d}  {old}')
if counts['GamePad.GetState('] == 0 or counts['new Random()'] != 1:
    sys.exit('unexpected source: edit counts look wrong')
