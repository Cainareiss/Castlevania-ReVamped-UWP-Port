using System;
using System.IO;
using UndertaleModLib.Util;

EnsureDataLoaded();
string root = Environment.GetEnvironmentVariable("CVR_PC_EXTRACT") ?? throw new Exception("CVR_PC_EXTRACT is not set");
string spriteFolder = Path.Combine(root, "Sprites");
string fontFolder = Path.Combine(root, "Fonts");
Directory.CreateDirectory(spriteFolder);
Directory.CreateDirectory(fontFolder);

using (TextureWorker worker = new TextureWorker())
{
    foreach (var sprite in Data.Sprites)
    {
        if (sprite == null || sprite.Textures == null) continue;
        for (int i = 0; i < sprite.Textures.Count; i++)
        {
            var item = sprite.Textures[i]?.Texture;
            if (item == null) continue;
            worker.ExportAsPNG(item, Path.Combine(spriteFolder, $"{sprite.Name.Content}_{i}.png"), null, true);
        }
    }
    foreach (var font in Data.Fonts)
    {
        if (font?.Texture == null) continue;
        worker.ExportAsPNG(font.Texture, Path.Combine(fontFolder, $"{font.Name.Content}.png"));
        using (var output = new StreamWriter(Path.Combine(fontFolder, $"glyphs_{font.Name.Content}.csv")))
        {
            output.WriteLine("character,x,y,width,height,shift,offset");
            foreach (var glyph in font.Glyphs)
                output.WriteLine($"{glyph.Character},{glyph.SourceX},{glyph.SourceY},{glyph.SourceWidth},{glyph.SourceHeight},{glyph.Shift},{glyph.Offset}");
        }
    }
}
Console.WriteLine($"Exported {Data.Sprites.Count} sprite records and {Data.Fonts.Count} fonts to {root}");
