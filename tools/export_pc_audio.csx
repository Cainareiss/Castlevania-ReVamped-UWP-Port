using System;
using System.IO;

EnsureDataLoaded();
string root = Environment.GetEnvironmentVariable("CVR_PC_EXTRACT") ?? throw new Exception("CVR_PC_EXTRACT is not set");
string folder = Path.Combine(root, "Audio");
Directory.CreateDirectory(folder);
int exported = 0;
foreach (var sound in Data.Sounds)
{
    if (sound == null) continue;
    byte[] content = sound.AudioFile?.Data;
    if (content == null && sound.AudioID >= 0 && sound.AudioID < Data.EmbeddedAudio.Count)
        content = Data.EmbeddedAudio[sound.AudioID]?.Data;
    if (content == null) continue;
    string extension = content.Length >= 4 && content[0] == 'R' && content[1] == 'I' && content[2] == 'F' && content[3] == 'F' ? ".wav" :
        content.Length >= 4 && content[0] == 'O' && content[1] == 'g' && content[2] == 'g' && content[3] == 'S' ? ".ogg" : ".bin";
    File.WriteAllBytes(Path.Combine(folder, sound.Name.Content + extension), content);
    exported++;
}
Console.WriteLine($"Exported {exported} named audio resources to {folder}");
