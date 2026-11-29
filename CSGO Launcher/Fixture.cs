using System;
using System.IO;
internal static class Fixture
{
    static void Main(string[] args)
    {
        File.WriteAllLines(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "fixture-result.txt"), new [] { Environment.CurrentDirectory, args.Length.ToString() });
    }
}
