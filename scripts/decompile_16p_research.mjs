import { mkdir, writeFile } from "node:fs/promises";
import { resolve } from "node:path";
import { Client } from "../rea/node_modules/@modelcontextprotocol/client/dist/index.mjs";
import { StdioClientTransport } from "../rea/node_modules/@modelcontextprotocol/client/dist/stdio.mjs";

const ROOT = resolve(import.meta.dirname, "..");
const DSR_EXE =
  process.env.DSR_EXE_PATH ||
  "C:\\Program Files (x86)\\Steam\\steamapps\\common\\DARK SOULS REMASTERED\\DarkSoulsRemastered.exe";
const ANALYSIS_DIR = resolve(ROOT, "analysis");
const OUT_DIR = resolve(ROOT, "decompiled", "16p_re");
const SEEDS_PATH = resolve(ANALYSIS_DIR, "16p_seeds.txt");
const CALL_TIMEOUT_MS = Number(process.env.REA_CLIENT_CALL_TIMEOUT_MS || 600000);

const TARGET_FUNCTIONS = [
  // GameDataMan core & 5-slot functions
  ["0x140754b10", "GameDataMan_Ctor"],
  ["0x140754ff0", "GameDataMan_Dtor"],
  ["0x14075532a", "GameDataMan_0x14075532a"],
  ["0x1407554f0", "GameDataMan_ResetGuests_0x1407554f0"],
  ["0x1407555d0", "GameDataMan_GetGuestSlot_0x1407555d0"],
  ["0x140755600", "GameDataMan_FindByPlayerId_0x140755600"],
  ["0x140755710", "GameDataMan_0x140755710"],
  ["0x140755960", "GameDataMan_0x140755960"],
  ["0x140755a40", "GameDataMan_0x140755a40"],
  ["0x140755da0", "GameDataMan_0x140755da0"],
  ["0x1407565df", "GameDataMan_0x1407565df"],
  ["0x140756840", "GameDataMan_0x140756840"],
  ["0x140756d10", "GameDataMan_0x140756d10"],
  ["0x1407573e0", "GameDataMan_0x1407573e0"],
  ["0x140757590", "GameDataMan_0x140757590"],
  ["0x140757990", "GameDataMan_0x140757990"],
  ["0x140758a30", "GameDataMan_0x140758a30"],
  ["0x140759030", "GameDataMan_0x140759030"],
  ["0x140759a30", "GameDataMan_0x140759a30"],

  // Callers of GetGuestSlot / FindByPlayerId & Session helpers
  ["0x14050ca90", "FrpgSessionManagerImp_0x14050ca90"],
  ["0x14050d130", "FrpgSessionManagerImp_0x14050d130"],
  ["0x14050d3b0", "FrpgSessionManagerImp_0x14050d3b0"],
  ["0x14050f2d0", "FrpgSessionManagerImp_0x14050f2d0"],
  ["0x14050ff30", "FrpgSessionManagerImp_0x14050ff30"],
  ["0x140517f60", "FrpgSessionManagerImp_0x140517f60"],
  ["0x140518260", "FrpgSessionManagerImp_0x140518260"],
  ["0x140505ee0", "SessionCaller_0x140505ee0"],
  ["0x1405069b7", "SessionCaller_0x1405069b7"],
  ["0x140507490", "SessionCaller_0x140507490"],
  ["0x14048f7e7", "Party_0x14048f7e7"],
  ["0x14048f870", "Party_0x14048f870"],
  ["0x14048f950", "Party_0x14048f950"],
  ["0x140492f10", "Party_0x140492f10"],
  ["0x1404934b0", "Party_0x1404934b0"],

  // Steam session transport & lobby creation
  ["0x141070c40", "SessionTransport_Create_0x141070c40"],
  ["0x1410876e0", "SteamLobby_CreateInternal_0x1410876e0"],
  ["0x141070990", "SessionTransport_Ctor_0x141070990"],
  ["0x141071ad0", "SessionTransport_IsActive_0x141071ad0"],
  ["0x1410713d0", "SessionTransport_GetMembers_0x1410713d0"],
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

  const client = new Client({ name: "dsr-16p-re", version: "1.0.0" });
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
