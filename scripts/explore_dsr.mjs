import { existsSync } from "node:fs";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import { resolve } from "node:path";
import { Client } from "../rea/node_modules/@modelcontextprotocol/client/dist/index.mjs";
import { StdioClientTransport } from "../rea/node_modules/@modelcontextprotocol/client/dist/stdio.mjs";

const ROOT = resolve(import.meta.dirname, "..");
const DSR_EXE =
  process.env.DSR_EXE_PATH ||
  "C:\\Program Files (x86)\\Steam\\steamapps\\common\\DARK SOULS REMASTERED\\DarkSoulsRemastered.exe";
const ANALYSIS_DIR = resolve(ROOT, "analysis");
const DECOMPILED_DIR = resolve(ROOT, "decompiled");
const SUBSYSTEMS_DIR = resolve(DECOMPILED_DIR, "subsystems");
const ALL_FUNCS_DIR = resolve(DECOMPILED_DIR, "all");
const SEEDS_PATH = resolve(ANALYSIS_DIR, "dsr_seeds.txt");
const SNAPSHOT_PATH = resolve(ANALYSIS_DIR, "dsr.snapshot.json");
const BUNDLE_PATH = resolve(ANALYSIS_DIR, "dsr_bundle.json");

const CALL_TIMEOUT_MS = Number(process.env.REA_CLIENT_CALL_TIMEOUT_MS || 600000);
const DECOMPILE_LIMIT = Number(process.env.DSR_DECOMPILE_LIMIT || 500);

function parseToolResult(res) {
  if (res.isError) {
    const text = res.content?.map((c) => c.text ?? "").join("\n") || "Unknown MCP error";
    throw new Error(text);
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
  const started = Date.now();
  const res = await client.callTool(
    { name, arguments: args },
    {
      timeout: CALL_TIMEOUT_MS,
      resetTimeoutOnProgress: true,
      maxTotalTimeout: CALL_TIMEOUT_MS * 2,
      onprogress: ({ progress, total, message }) => {
        const elapsed = Math.round((Date.now() - started) / 1000);
        console.error(`[${name} +${elapsed}s] ${progress ?? ""}/${total ?? ""} ${message ?? ""}`);
      },
    },
  );
  return parseToolResult(res);
}

async function safeCall(client, name, args = {}) {
  try {
    return { ok: true, data: await callTool(client, name, args) };
  } catch (err) {
    console.error(`[WARN] ${name} failed: ${err.message}`);
    return { ok: false, error: err.message };
  }
}

function sanitizeName(name) {
  return String(name || "unknown").replace(/[^a-zA-Z0-9._-]+/g, "_").slice(0, 96);
}

function categorizeName(name) {
  const n = name.toLowerCase();
  if (n.includes("msb") || n.includes("mapstudio")) return "map_editor";
  if (n.includes("pad") || n.includes("input") || n.includes("directinput")) return "input";
  if (n.includes("jump") || n.includes("fall") || n.includes("actionctrl") || n.includes("havok") || n.includes("hkp")) return "physics_action";
  if (n.includes("playerins") || n.includes("chrins") || n.includes("worldchrman")) return "character";
  if (n.includes("gameparam")) return "params";
  return "other";
}

async function main() {
  await mkdir(ANALYSIS_DIR, { recursive: true });
  await mkdir(SUBSYSTEMS_DIR, { recursive: true });

  const seedLines = (await readFile(SEEDS_PATH, "utf8"))
    .split(/\r?\n/)
    .filter((l) => l && !l.startsWith("#"));
  const seededFunctions = [];
  for (const line of seedLines) {
    const [addr, kind, name] = line.split("\t");
    if (kind === "function") seededFunctions.push({ addr, name: name || addr });
  }

  const env = {
    ...process.env,
    REA_ANALYSIS_PROVIDER: "ghidra",
    REA_GHIDRA_SEED_FILE: SEEDS_PATH,
    REA_GHIDRA_DISABLED_ANALYZERS:
      process.env.REA_GHIDRA_DISABLED_ANALYZERS ??
      [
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
    REA_GHIDRA_STARTUP_TIMEOUT_MS:
      process.env.REA_GHIDRA_STARTUP_TIMEOUT_MS ?? "300000",
    GHIDRA_HEADLESS_MAXMEM: process.env.GHIDRA_HEADLESS_MAXMEM ?? "6G",
  };

  console.error(`Starting REA MCP server with ${seededFunctions.length} seeded functions...`);
  const transport = new StdioClientTransport({
    command: process.execPath,
    args: [resolve(ROOT, "rea/scripts/rea.mjs"), "mcp"],
    env,
  });

  const client = new Client({ name: "dsr-explorer", version: "1.0.0" });
  await client.connect(transport);

  try {
    await safeCall(client, "update_analysis_settings", {
      changes: [{ action: "set", setting: "delivery.agent_result_budget_bytes", value: 10485760 }],
    });

    const opened = await callTool(client, "open_binary", {
      path: DSR_EXE,
      provider_id: "ghidra",
    });
    await writeFile(resolve(ANALYSIS_DIR, "dsr_open.json"), JSON.stringify(opened, null, 2));

    console.error("Running binary_overview (seeded Ghidra startup)...");
    const overview = await callTool(client, "binary_overview", {});
    await writeFile(resolve(ANALYSIS_DIR, "dsr_overview.json"), JSON.stringify(overview, null, 2));
    console.error("binary_overview completed!");

    const segments = await safeCall(client, "list_segments", {});
    await writeFile(resolve(ANALYSIS_DIR, "dsr_segments.json"), JSON.stringify(segments, null, 2));

    // Decompile all seeded functions grouped by subsystem into decompiled/subsystems/<category>/
    console.error(`Batch decompiling ${seededFunctions.length} seeded functions...`);
    const nameByAddr = new Map(seededFunctions.map((f) => [f.addr.toLowerCase(), f.name]));
    let written = 0;

    for (let i = 0; i < seededFunctions.length; i += 20) {
      const chunk = seededFunctions.slice(i, i + 20).map((f) => f.addr);
      const batch = await safeCall(client, "batch_decompile", {
        addresses: chunk,
        detail: "complete",
      });
      if (!batch.ok) continue;
      const evId = batch.data?.evidence_id ?? "unknown";
      const items = batch.data?.normalized_result?.items ?? batch.data?.normalized_result?.results ?? [];
      for (const item of items) {
        const code = item?.pseudocode;
        const procAddr = item?.procedure?.address ?? item?.address;
        if (!code || !procAddr) continue;
        const procName = item?.procedure?.name ?? nameByAddr.get(procAddr.toLowerCase()) ?? procAddr;
        const category = categorizeName(procName);
        const catDir = resolve(SUBSYSTEMS_DIR, category);
        await mkdir(catDir, { recursive: true });
        const fileName = `${sanitizeName(procName)}_${sanitizeName(procAddr)}.c`;
        const header = [
          `/*`,
          ` * Binary: DarkSoulsRemastered.exe`,
          ` * Subsystem: ${category}`,
          ` * Address: ${procAddr}`,
          ` * Symbol/Seed: ${procName}`,
          ` * REA Evidence ID: ${evId}`,
          ` */`,
          ``,
        ].join("\n");
        await writeFile(resolve(catDir, fileName), header + code + "\n");
        written++;
      }
    }
    console.error(`Wrote ${written} subsystem .c files into ${SUBSYSTEMS_DIR}`);

    console.error(`Running decompile_all (limit=${DECOMPILE_LIMIT}) into ${ALL_FUNCS_DIR}...`);
    const hasJournal = existsSync(resolve(ALL_FUNCS_DIR, "decompile-journal.jsonl"));
    const decompAll = await safeCall(client, "decompile_all", {
      output_directory: ALL_FUNCS_DIR,
      layout: "address",
      resume: hasJournal,
      limit: DECOMPILE_LIMIT,
    });
    await writeFile(resolve(ANALYSIS_DIR, "dsr_decompile_all.json"), JSON.stringify(decompAll, null, 2));

    console.error(`Exporting Evidence bundle to ${BUNDLE_PATH}...`);
    const exported = await safeCall(client, "export_evidence_bundle", {
      path: BUNDLE_PATH,
      overwrite: true,
    });
    await writeFile(resolve(ANALYSIS_DIR, "dsr_export_bundle.json"), JSON.stringify(exported, null, 2));

    await safeCall(client, "close_binary", {
      snapshot_path: SNAPSHOT_PATH,
      overwrite: true,
    });

    console.error("Done!");
  } finally {
    await client.close().catch(() => {});
  }
}

main().catch((err) => {
  console.error("FATAL:", err);
  process.exit(1);
});
