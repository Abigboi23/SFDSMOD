import { mkdir, writeFile } from "node:fs/promises";
import { resolve } from "node:path";
import { Client } from "../rea/node_modules/@modelcontextprotocol/client/dist/index.mjs";
import { StdioClientTransport } from "../rea/node_modules/@modelcontextprotocol/client/dist/stdio.mjs";

const ROOT = resolve(import.meta.dirname, "..");
const DSR_EXE =
  process.env.DSR_EXE_PATH ||
  "C:\\Program Files (x86)\\Steam\\steamapps\\common\\DARK SOULS REMASTERED\\DarkSoulsRemastered.exe";
const ANALYSIS_DIR = resolve(ROOT, "analysis");
const OUT_DIR = resolve(ROOT, "decompiled", "bind_lobby_re");
const SEEDS_PATH = resolve(ANALYSIS_DIR, "bind_lobby_seeds.txt");
const CALL_TIMEOUT_MS = Number(process.env.REA_CLIENT_CALL_TIMEOUT_MS || 600000);

const TARGET_FUNCTIONS = [
  // WorldChrManImp remote slot binding & pool helpers
  ["0x1403718f0", "WorldChrMan_BindRemoteSlot_0x1403718f0"],
  ["0x14033f7a0", "WorldChrMan_PoolFindOrAlloc_0x14033f7a0"],
  ["0x140371d90", "WorldChrMan_FindRemoteByOnlineId_0x140371d90"],
  ["0x14033ec10", "WorldChrMan_PoolEntryAt_0x14033ec10"],
  ["0x14036e1b0", "WorldChrMan_AllocAllPools_0x14036e1b0"],

  // SteamLobby_CreateInternal + task object (vtable 0x1415389f8) + SteamMatchingSystem + SteamSessionLight
  ["0x1410876e0", "SteamLobby_CreateInternal_0x1410876e0"],
  ["0x141086a10", "SteamLobbyTask_Ctor_0x141086a10"],
  ["0x1410875e0", "SteamLobbyTask_v3_0x1410875e0"],
  ["0x141087670", "SteamLobbyTask_v4_0x141087670"],
  ["0x141089490", "SteamLobbyTask_v5_Run_0x141089490"],
  ["0x1410875a0", "SteamLobbyTask_v6_0x1410875a0"],
  ["0x141089d00", "SteamLobbyTask_v7_0x141089d00"],
  ["0x141089d10", "SteamLobbyTask_v8_0x141089d10"],
  ["0x141087530", "SteamLobbyTask_v9_0x141087530"],
  ["0x141087420", "SteamLobbyTask_v11_0x141087420"],
  ["0x141087ee0", "SteamLobby_GetMembers_0x141087ee0"],
  ["0x141070a70", "SessionTransport_Init_0x141070a70"],
  ["0x1410a04c0", "SteamTaskQueue_Push_0x1410a04c0"],
  ["0x1410b3dd0", "SteamMatchingSystem_v0_0x1410b3dd0"],
  ["0x1410b3e50", "SteamMatchingSystem_v1_0x1410b3e50"],
  ["0x1410b4060", "SteamMatchingSystem_v2_0x1410b4060"],
  ["0x1410b3fd0", "SteamMatchingSystem_v3_0x1410b3fd0"],
  ["0x1410b7100", "SteamSessionLight_OnLobbyCreated_0x1410b7100"],
  ["0x1410b7140", "SteamSessionLight_OnLobbyEnter_0x1410b7140"],

  // TitleStep_forWin32 main menu flow
  ["0x140801970", "TitleStep_Ctor_0x140801970"],
  ["0x140808e10", "TitleStep_v1_0x140808e10"],
  ["0x140808f30", "TitleStep_v2_0x140808f30"],
  ["0x140808fc0", "TitleStep_v4_0x140808fc0"],
  ["0x140809180", "TitleStep_v3_0x140809180"],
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

  const client = new Client({ name: "dsr-bind-lobby-re", version: "1.0.0" });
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
