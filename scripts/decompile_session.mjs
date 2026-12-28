import { mkdir, writeFile } from "node:fs/promises";
import { resolve } from "node:path";
import { Client } from "../rea/node_modules/@modelcontextprotocol/client/dist/index.mjs";
import { StdioClientTransport } from "../rea/node_modules/@modelcontextprotocol/client/dist/stdio.mjs";

const ROOT = resolve(import.meta.dirname, "..");
const DSR_EXE =
  process.env.DSR_EXE_PATH ||
  "C:\\Program Files (x86)\\Steam\\steamapps\\common\\DARK SOULS REMASTERED\\DarkSoulsRemastered.exe";
const ANALYSIS_DIR = resolve(ROOT, "analysis");
const OUT_DIR = resolve(ROOT, "decompiled", "session_re");
const SEEDS_PATH = resolve(ANALYSIS_DIR, "session_seeds.txt");
const CALL_TIMEOUT_MS = Number(process.env.REA_CLIENT_CALL_TIMEOUT_MS || 600000);

const TARGET_FUNCTIONS = [
  ["0x1405094e0", "FrpgSessionManagerImp_Ctor"],
  ["0x140509ba0", "FrpgSessionManagerImp_Dtor"],
  ["0x140509e50", "FrpgSessionManagerImp_0x140509e50"],
  ["0x14050a1f0", "FrpgSessionManagerImp_0x14050a1f0"],
  ["0x14050a300", "FrpgSessionManagerImp_0x14050a300"],
  ["0x14050a410", "FrpgSessionManagerImp_0x14050a410"],
  ["0x14050a5c0", "FrpgSessionManagerImp_0x14050a5c0"],
  ["0x14050a740", "FrpgSessionManagerImp_ref_f4_0x14050a740"],
  ["0x14050ab20", "FrpgSessionManagerImp_0x14050ab20"],
  ["0x14050acd0", "FrpgSessionManagerImp_0x14050acd0"],
  ["0x14050af20", "FrpgSessionManagerImp_0x14050af20"],
  ["0x14050b0a0", "FrpgSessionManagerImp_0x14050b0a0"],
  ["0x14050b540", "FrpgSessionManagerImp_0x14050b540"],
  ["0x14050b6b0", "FrpgSessionManagerImp_0x14050b6b0"],
  ["0x14050b960", "FrpgSessionManagerImp_0x14050b960"],
  ["0x14050be70", "FrpgSessionManagerImp_0x14050be70"],
  ["0x14050bfd0", "FrpgSessionManagerImp_0x14050bfd0"],
  ["0x14050c1d0", "FrpgSessionManagerImp_0x14050c1d0"],
  ["0x14050c5d0", "FrpgSessionManagerImp_0x14050c5d0"],
  ["0x14050ca90", "FrpgSessionManagerImp_0x14050ca90"],
  ["0x14050d2c0", "FrpgSessionManagerImp_0x14050d2c0"],
  ["0x1400ee130", "Session_ref_f4_0x1400ee130"],
  ["0x1400f12a0", "Session_ref_f4_0x1400f12a0"],
  ["0x14010e770", "Session_ref_f4_0x14010e770"],
  ["0x14010f900", "Session_ref_f4_0x14010f900"],
  ["0x14028b480", "Session_CreateSuccess_0x14028b480"],
  ["0x14028c980", "Session_ref_f4_0x14028c980"],
  ["0x1400c5df0", "SteamInterfaces_Init_0x1400c5df0"],
  ["0x1402c8730", "InitSessionManagers_0x1402c8730"],
  ["0x14036d8d0", "WorldChrManImp_Ctor"],
  ["0x14036de00", "WorldChrManImp_PostCtor_0x14036de00"],
  ["0x140369c00", "WorldChrManImp_SlotInit_0x140369c00"],
  ["0x1403de950", "WorldChrMan_DescInit1_0x1403de950"],
  ["0x1403dee30", "WorldChrMan_DescInit2_0x1403dee30"],
  ["0x1403df0f0", "WorldChrMan_DescInit3_0x1403df0f0"],
  ["0x14048dce0", "PartyMember_0x14048dce0"],
  ["0x14048dcf0", "GetPartyMemberNum_InvadeType_0x14048dcf0"],
  ["0x14048dda0", "GetPartyMemberNum_VowType_0x14048dda0"],
];

function parseToolResult(res) {
  if (res.isError) {
    throw new Error(res.content?.map((c) => c.text ?? "").join("\n") || "Unknown MCP error");
  }
  if (res.structuredContent) return res.structuredContent;
  const firstText = res.content?.find((c) => c.type === "text")?.text;
  if (!firstText) return res;
  try {
    return JSON.parse(firstText);
  } catch {
    return { rawText: firstText };
  }
}

async function callTool(client, name, args = {}) {
  const res = await client.callTool(
    { name, arguments: args },
    { timeout: CALL_TIMEOUT_MS, resetTimeoutOnProgress: true, maxTotalTimeout: CALL_TIMEOUT_MS * 2 },
  );
  return parseToolResult(res);
}

async function main() {
  await mkdir(ANALYSIS_DIR, { recursive: true });
  await mkdir(OUT_DIR, { recursive: true });

  const seedContent = TARGET_FUNCTIONS.map(([addr, name]) => `${addr}\tfunction\t${name}`).join("\n") + "\n";
  await writeFile(SEEDS_PATH, seedContent, "utf8");

  const env = {
    ...process.env,
    REA_ANALYSIS_PROVIDER: "ghidra",
    REA_GHIDRA_SEED_FILE: SEEDS_PATH,
    REA_GHIDRA_DISABLED_ANALYZERS: [
      "Decompiler Parameter ID",
      "Decompiler Switch Analysis",
      "Call Convention ID",
      "Stack",
      "Non-Returning Functions - Discovered",
      "Function ID",
      "Aggressive Instruction Finder",
      "Windows x86 PE Exception Handling",
      "x86 Constant Reference Analyzer",
      "WindowsPE x86 Propagate External Parameters",
      "Shared Return Calls",
      "Create Address Tables",
      "Scalar Operand References",
      "Data Reference",
      "Reference",
      "Subroutine References",
      "Disassemble Entry Points",
      "ASCII Strings",
      "Apply Data Archives",
      "Condense Filler Bytes",
      "Embedded Media",
      "WindowsResourceReference",
      "Windows x86 PE RTTI Analyzer",
    ].join(","),
    REA_GHIDRA_STARTUP_TIMEOUT_MS: "300000",
    GHIDRA_HEADLESS_MAXMEM: "6G",
  };

  const transport = new StdioClientTransport({
    command: process.execPath,
    args: [resolve(ROOT, "rea/scripts/rea.mjs"), "mcp"],
    env,
  });

  const client = new Client({ name: "dsr-session-re", version: "1.0.0" });
  await client.connect(transport);

  try {
    await callTool(client, "update_analysis_settings", {
      changes: [{ action: "set", setting: "delivery.agent_result_budget_bytes", value: 10485760 }],
    });
    await callTool(client, "open_binary", { path: DSR_EXE, provider_id: "ghidra" });
    await callTool(client, "binary_overview", {});

    const nameMap = new Map(TARGET_FUNCTIONS.map(([a, n]) => [a.toLowerCase(), n]));
    let written = 0;

    for (let i = 0; i < TARGET_FUNCTIONS.length; i += 20) {
      const chunk = TARGET_FUNCTIONS.slice(i, i + 20).map(([a]) => a);
      const batch = await callTool(client, "batch_decompile", { addresses: chunk, detail: "complete" });
      const evId = batch?.evidence_id ?? "unknown";
      const items = batch?.normalized_result?.items ?? batch?.normalized_result?.results ?? [];
      for (const item of items) {
        const code = item?.pseudocode;
        const addr = item?.procedure?.address ?? item?.address;
        if (!code || !addr) continue;
        const name = nameMap.get(addr.toLowerCase()) ?? item?.procedure?.name ?? addr;
        const header = `/*\n * Address: ${addr}\n * Name: ${name}\n * REA Evidence ID: ${evId}\n */\n\n`;
        await writeFile(resolve(OUT_DIR, `${name}.c`), header + code + "\n");
        written++;
      }
    }
    console.log(`Wrote ${written} decompiled files to ${OUT_DIR}`);
    await callTool(client, "close_binary", {});
  } finally {
    await client.close();
  }
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
