# [MemMap]::Scan(pid): a process's address space as allocations (base, committed, resident and reserved bytes, protection, kind, file). Used by memmap.ps1.
Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class MemMap {
  [StructLayout(LayoutKind.Sequential)] public struct MBI { public IntPtr BaseAddress, AllocationBase; public uint AllocationProtect; public uint pad1; public IntPtr RegionSize; public uint State, Protect, Type, pad2; }
  [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  [DllImport("kernel32.dll")] static extern IntPtr VirtualQueryEx(IntPtr h, IntPtr addr, out MBI mbi, IntPtr len);
  [StructLayout(LayoutKind.Sequential)] public struct WSEX { public IntPtr Va; public IntPtr Attr; }
  [DllImport("psapi.dll")] static extern bool QueryWorkingSetEx(IntPtr h, [In, Out] WSEX[] pv, int cb);
  [DllImport("psapi.dll", CharSet = CharSet.Unicode)] static extern uint GetMappedFileNameW(IntPtr h, IntPtr addr, StringBuilder name, uint size);
  public class Block { public long Base; public long Committed; public long Reserved; public long Resident; public uint Protect; public string Kind; public string File; }
  public static List<Block> Scan(int pid) {
    IntPtr h = OpenProcess(0x0410, false, pid);   // QUERY_INFORMATION | VM_READ (QueryWorkingSetEx needs QUERY_INFORMATION)
    if (h == IntPtr.Zero) throw new Exception("cannot open process " + pid);
    var blocks = new Dictionary<long, Block>(); long addr = 0; MBI m;
    while (VirtualQueryEx(h, new IntPtr(addr), out m, new IntPtr(Marshal.SizeOf(typeof(MBI)))) != IntPtr.Zero) {
      long size = m.RegionSize.ToInt64();
      if (m.State != 0x10000) {   // not MEM_FREE
        long b = m.AllocationBase.ToInt64(); Block k;
        if (!blocks.TryGetValue(b, out k)) {
          k = new Block { Base = b, Kind = m.Type == 0x20000 ? "private" : m.Type == 0x40000 ? "mapped" : "image" };
          if (m.Type != 0x20000) { var sb = new StringBuilder(512); if (GetMappedFileNameW(h, m.AllocationBase, sb, 512) > 0) k.File = sb.ToString(); }
          blocks[b] = k;
        }
        if (m.State == 0x1000) {
          k.Committed += size; if (k.Protect == 0) k.Protect = m.Protect;
          long pages = size / 4096; var q = new WSEX[pages];   // which pages are in the working set
          for (long i = 0; i < pages; i++) q[i].Va = new IntPtr(m.BaseAddress.ToInt64() + i * 4096);
          if (pages > 0 && QueryWorkingSetEx(h, q, (int)(pages * Marshal.SizeOf(typeof(WSEX))))) foreach (var e in q) if ((e.Attr.ToInt64() & 1) != 0) k.Resident += 4096;
        } else k.Reserved += size;
      }
      addr = m.BaseAddress.ToInt64() + size; if (addr <= 0) break;
    }
    CloseHandle(h);
    return new List<Block>(blocks.Values);
  }
}
'@
