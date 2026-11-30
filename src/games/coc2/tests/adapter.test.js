"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");

require("../adapter.js");
const adapter = globalThis.VNRevivalGameAdapter;

test("CoC2 adapter exposes its game-specific DOM categories", () => {
  assert.match(adapter.categorySelectors.story, /scene|story/i);
  assert.match(adapter.categorySelectors.control, /button/i);
  assert.match(adapter.categorySelectors.control, /select/i);
  assert.match(adapter.categorySelectors.tooltip, /hover/i);
  assert.ok(adapter.contextSelectors.includes("select"));
  assert.ok(adapter.contextSelectors.includes("[role='tooltip']"));
  assert.ok(adapter.privateSelectors.includes("[data-coc2-private]"));
});

test("CoC2 corrects the Spanish Google credits without changing other translations", () => {
  const source = "Lead Writing: Savin | Lead Coding: UpcastDrake | Lead Arting: Moira\nEditing by";
  const mistranslated = "Guion principal: Savin | Codificación de clientes potenciales: UpcastDrake | Arte principal: Moira\nEdición de";
  const corrected = "Guion principal: Savin | Programación principal: UpcastDrake | Arte principal: Moira\nEdición:";
  assert.equal(adapter.correctTranslation(source, mistranslated, "es", "google"), corrected);
  assert.equal(adapter.correctTranslation(source, corrected, "es", "google"), corrected);
  assert.equal(adapter.correctTranslation(source, mistranslated, "es-419", "google"), mistranslated);
  assert.equal(adapter.correctTranslation(source, mistranslated, "es", "openai-compatible"), mistranslated);
  assert.equal(adapter.correctTranslation("Another source", mistranslated, "es", "google"), mistranslated);
});
