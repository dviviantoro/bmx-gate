// The simple build guide: remembers ticks and addresses in this browser, shows
// progress, and runs the two helper tools that talk to the boards over USB:
//   "Read the address" (light indicator)  and  "Pair" (gate controller).
// Installing the firmware itself is done by ESP Web Tools (the <esp-web-install-button>s).
import { normaliseMac, readLightMac, pairGate, openSerial } from "./serial-helper.js";

const PREFIX = "bmxsimple:";
const store = {
  get(key) { try { return localStorage.getItem(PREFIX + key); } catch (e) { return null; } },
  set(key, value) { try { localStorage.setItem(PREFIX + key, value); } catch (e) { /* storage blocked */ } },
  remove(key) { try { localStorage.removeItem(PREFIX + key); } catch (e) { /* storage blocked */ } },
  clear() {
    try {
      Object.keys(localStorage).filter((k) => k.startsWith(PREFIX)).forEach((k) => localStorage.removeItem(k));
    } catch (e) { /* storage blocked */ }
  },
};

const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

const hasSerial = Boolean(navigator.serial) && window.isSecureContext;
if (!hasSerial) document.documentElement.classList.add("no-serial");

// ---------- ticks and progress ----------
function updateProgress() {
  $$(".stops a[data-mission]").forEach((dot) => {
    const boxes = $$(`#${dot.dataset.mission} .donebox input[type=checkbox]`);
    dot.classList.toggle("done", boxes.length > 0 && boxes.every((b) => b.checked));
  });
}

$$("ul.ticks").forEach((list) => {
  $$("input[type=checkbox]", list).forEach((box, i) => {
    const key = `tick:${list.id || "list"}:${i}`;
    box.checked = store.get(key) === "1";
    box.addEventListener("change", () => {
      if (box.checked) store.set(key, "1"); else store.remove(key);
      updateProgress();
    });
  });
});
updateProgress();

$("[data-clear]")?.addEventListener("click", () => {
  if (confirm("Forget every tick and every saved address on this page?")) {
    store.clear();
    location.reload();
  }
});

// ---------- saved addresses ----------
const savedAddress = (gate) => store.get(`light:${gate}`) || "";

// ---------- small helpers ----------
function say(element, kind, message, tips = []) {
  element.className = `status show ${kind}`;
  element.replaceChildren();
  const text = document.createElement("div");
  text.textContent = message;
  element.append(text);
  if (tips.length) {
    const list = document.createElement("ul");
    tips.forEach((tip) => {
      const item = document.createElement("li");
      item.textContent = tip;
      list.append(item);
    });
    element.append(list);
  }
}

const chosen = (name) => document.querySelector(`input[name="${name}"]:checked`)?.value || "1";

class Friendly extends Error {}

/** Lets the person pick a port, opens it, runs the job, and always closes it. */
async function withPort(job) {
  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (error) {
    if (error.name === "NotFoundError") {
      throw new Friendly("No port was chosen. Click the button again and pick your board from the list.");
    }
    throw error;
  }
  try {
    await port.open({ baudRate: 115200 });
  } catch (error) {
    throw new Friendly("The port would not open. Another program or browser tab may be using it. " +
      "Close any serial monitor (Arduino, PlatformIO, other tabs), unplug the cable, plug it back in and try again.");
  }
  const serial = openSerial(port);
  try {
    return await job(serial);
  } finally {
    await serial.close();
  }
}

function explain(error) {
  if (error instanceof Friendly) return error.message;
  if (/closed/i.test(error.message)) return "The USB connection was lost. Check the cable and try again.";
  return `Something unexpected went wrong: ${error.message}`;
}

// ---------- tool 1: read the light indicator's address ----------
const readButton = $("[data-read]");
if (readButton) {
  const status = $("[data-read-status]");
  const result = $("[data-read-result]");

  readButton.addEventListener("click", async () => {
    const gate = chosen("read-gate");
    readButton.disabled = true;
    result.hidden = true;
    try {
      const mac = await withPort(async (serial) => {
        say(status, "busy", "Listening to the light. Now tap RST to GND on the light, or switch it off and on. Waiting up to 30 seconds.");
        return readLightMac(serial, { timeoutMs: 30000 });
      });
      if (mac) {
        store.set(`light:${gate}`, mac);
        $("[data-address]").textContent = mac;
        $("[data-saved-for]").textContent = gate;
        result.hidden = false;
        say(status, "ok", "Got it.");
        const pairInput = $("[data-pair-address]");
        if (pairInput && chosen("pair-gate") === gate) pairInput.value = mac;
      } else {
        say(status, "warn", "The light did not say anything.", [
          "Is the flash jumper (GPIO0 to GND) open now? If it is closed the light is still waiting for new software.",
          "Did you tap RST to GND, or switch the light off and on, after clicking the button?",
          "Are the adapter's TX and RX the right way round? Adapter TX goes to ESP-01 RX, and the other way round.",
          "Still nothing? You can also read the address in the install window: choose “Logs & Console”, then reset the light.",
        ]);
      }
    } catch (error) {
      say(status, "error", explain(error));
    } finally {
      readButton.disabled = false;
    }
  });

  $("[data-copy-address]")?.addEventListener("click", async (event) => {
    try {
      await navigator.clipboard.writeText($("[data-address]").textContent);
      event.target.textContent = "Copied";
      setTimeout(() => { event.target.textContent = "Copy"; }, 1500);
    } catch (error) {
      event.target.textContent = "Select it and copy";
    }
  });
}

// ---------- tool 2: pair the gate controller with its light ----------
const pairButton = $("[data-pair]");
if (pairButton) {
  const status = $("[data-pair-status]");
  const input = $("[data-pair-address]");

  const fill = () => { input.value = savedAddress(chosen("pair-gate")); };
  $$('input[name="pair-gate"]').forEach((radio) => radio.addEventListener("change", fill));
  fill();

  pairButton.addEventListener("click", async () => {
    const mac = normaliseMac(input.value);
    if (!mac) {
      say(status, "error", "That does not look like an address.", [
        "It is six pairs of letters and numbers, like A4:CF:12:9B:7E:01.",
        "Read it again in Mission 3, or copy it from the sticker on the light.",
      ]);
      input.focus();
      return;
    }
    input.value = mac;
    pairButton.disabled = true;
    try {
      const outcome = await withPort((serial) => pairGate(serial, mac, {
        onProgress(stage, attempt) {
          if (stage === "sending") {
            say(status, "busy", attempt === 1
              ? "Sending the address to the gate controller."
              : `Still sending the address (try ${attempt}). The board may be restarting.`);
          } else {
            say(status, "busy", "Saved. Waiting for the light indicator to answer.");
          }
        },
      }));
      if (outcome.status === "connected") {
        say(status, "ok", "Paired. The light indicator answered.", [
          "The gate controller remembers it, even after it is unplugged.",
          "On the gate controller, the middle status light (LED 2) should be green now.",
        ]);
      } else if (outcome.status === "saved") {
        say(status, "warn", "Saved, but the light indicator has not answered yet.", [
          "Is the light indicator switched on, finished its start-up test, and close by?",
          "Is this address really the light's own? Read it again in Mission 3 if you are not sure.",
          "Wait a few seconds and click Pair again to check.",
        ]);
      } else if (outcome.status === "rejected") {
        say(status, "error", "The gate controller did not accept that address.", [
          "It needs six pairs of letters and numbers, like A4:CF:12:9B:7E:01.",
        ]);
      } else {
        say(status, "error", "The gate controller did not answer.", [
          "Is this the gate controller (the ESP32-C3 board) and not the light indicator?",
          "Has the real gate controller software been installed (step 3 above)?",
          "Is the USB-C cable a data cable? Some cables only charge.",
          "Unplug the cable, plug it back in, and try again.",
        ]);
      }
    } catch (error) {
      say(status, "error", explain(error));
    } finally {
      pairButton.disabled = false;
    }
  });
}
