package com.virtualsteering

/** Where dashboards are kept. On the phone this is SharedPreferences; tests use a map. */
interface KeyValueStore { fun get(key: String): String?; fun put(key: String, value: String); fun remove(key: String) }
class MemoryStore : KeyValueStore {
    val map = HashMap<String, String>()
    override fun get(key: String) = map[key]
    override fun put(key: String, value: String) { map[key] = value }
    override fun remove(key: String) { map.remove(key) }
}

/**
 * All custom dashboards, the default one, and the dashboard each game profile uses. The factory dashboard is not stored:
 * [FACTORY_ID] always means "the original dashboard" and cannot be changed or deleted. Nothing is written while a dashboard is
 * drawn: callers save when the user finishes editing. Unreadable stored dashboards are skipped, never fatal.
 */
class DashboardRepository(private val kv: KeyValueStore, private val newId: () -> String = { "d_" + java.lang.Long.toString(System.nanoTime(), 36) }) {
    companion object { const val FACTORY_ID = DashboardLimits.FACTORY_ID; private const val INDEX = "dash.index"; private const val DEFAULT = "dash.default" }

    private fun ids(): List<String> = try { (JsonLite.parse(kv.get(INDEX) ?: "[]") as? List<*>)?.filterIsInstance<String>() ?: emptyList() } catch (_: JsonError) { emptyList() }
    private fun saveIds(l: List<String>) = kv.put(INDEX, JsonLite.write(l))

    /** Names of the custom dashboards (id to name), in creation order. */
    fun list(): List<Pair<String, String>> = ids().mapNotNull { id -> load(id)?.let { id to it.name } }

    fun load(id: String): Dashboard? {
        if (id == FACTORY_ID) return null
        val text = kv.get("dash.$id") ?: return null
        return DashboardJson.decode(text).dashboard?.let { if (it.id == id) it else it.with(id = id) }
    }

    /** Creates a dashboard from a template. Null if the limit is reached. */
    fun create(templateId: String, name: String): Dashboard? {
        if (ids().size >= DashboardLimits.MAX_DASHBOARDS) return null
        var id = newId(); while (kv.get("dash.$id") != null) id += "x"
        val d = DashboardTemplates.build(templateId, id, name.trim().take(DashboardLimits.MAX_NAME).ifEmpty { "Dashboard" })
        save(d); return d
    }

    fun save(d: Dashboard) {
        if (d.id == FACTORY_ID) return
        val text = DashboardJson.encode(d)
        if (text.length > DashboardLimits.MAX_JSON) return
        kv.put("dash.${d.id}", text)
        val l = ids(); if (d.id !in l) saveIds(l + d.id)
    }

    fun rename(id: String, name: String) { load(id)?.let { save(it.with(name = name.trim().take(DashboardLimits.MAX_NAME).ifEmpty { it.name })) } }

    fun duplicate(id: String): Dashboard? {
        val src = if (id == FACTORY_ID) DashboardTemplates.build("racing", "", "") else load(id) ?: return null
        if (ids().size >= DashboardLimits.MAX_DASHBOARDS) return null
        var nid = newId(); while (kv.get("dash.$nid") != null) nid += "x"
        val copy = Dashboard(nid, if (id == FACTORY_ID) "My dashboard" else (src.name + " copy").take(DashboardLimits.MAX_NAME), src.widgets)
        save(copy); return copy
    }

    fun delete(id: String) {
        if (id == FACTORY_ID) return
        kv.remove("dash.$id"); saveIds(ids() - id)
        if (kv.get(DEFAULT) == id) kv.remove(DEFAULT)
        for (k in profileKeys()) if (kv.get(k) == id) kv.remove(k)
    }

    // ---- which dashboard opens ----
    fun defaultId(): String = kv.get(DEFAULT)?.takeIf { it == FACTORY_ID || load(it) != null } ?: FACTORY_ID
    fun setDefault(id: String) { if (id == FACTORY_ID) kv.remove(DEFAULT) else if (load(id) != null) kv.put(DEFAULT, id) }
    /** The dashboard for a game profile: its own choice, else the default, else the factory one. */
    fun idFor(profileId: String): String = kv.get("dash.profile.$profileId")?.takeIf { it == FACTORY_ID || load(it) != null } ?: defaultId()
    fun setForProfile(profileId: String, id: String?) { if (id == null) kv.remove("dash.profile.$profileId") else kv.put("dash.profile.$profileId", id); trackProfile(profileId) }
    private fun trackProfile(p: String) { val l = (try { JsonLite.parse(kv.get("dash.profiles") ?: "[]") as? List<*> } catch (_: JsonError) { null })?.filterIsInstance<String>() ?: emptyList(); if (p !in l) kv.put("dash.profiles", JsonLite.write(l + p)) }
    private fun profileKeys(): List<String> = (try { JsonLite.parse(kv.get("dash.profiles") ?: "[]") as? List<*> } catch (_: JsonError) { null })?.filterIsInstance<String>()?.map { "dash.profile.$it" } ?: emptyList()

    // ---- sharing ----
    fun export(id: String): String? = load(id)?.let { DashboardJson.encode(it) }
    /** Imports untrusted text as a NEW dashboard (never overwrites). */
    fun import(text: String): DashboardJson.Result {
        val r = DashboardJson.decode(text)
        val d = r.dashboard ?: return r
        if (ids().size >= DashboardLimits.MAX_DASHBOARDS) return DashboardJson.Result(null, r.warnings, "too many dashboards")
        var nid = newId(); while (kv.get("dash.$nid") != null) nid += "x"
        val saved = Dashboard(nid, d.name, d.widgets); save(saved)
        return DashboardJson.Result(saved, r.warnings)
    }
}
