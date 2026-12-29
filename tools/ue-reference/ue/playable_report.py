# TERRALAB-PLAYABLE-EXPERIENCE-1: read-only PIE state dump.
# Run via Monolith run_python execute_file: playable_report.py <out_json>
import unreal as u, json, sys, math, traceback

OUT = sys.argv[1] if len(sys.argv) > 1 else 'C:/Users/Hasee/Desktop/projekt/Game-Playable/Game/Saved/TerraPlay/report.json'

def v3(v):
    try:
        return [round(float(v.x), 2), round(float(v.y), 2), round(float(v.z), 2)]
    except Exception:
        return str(v)

def enum_name(x):
    try:
        return str(x).split('.')[-1].split(':')[-1]
    except Exception:
        return str(x)

def state_of(a, comp_cls):
    out = {}
    if not a:
        return None
    try:
        out['name'] = a.get_name()
        out['class'] = a.get_class().get_name()
        out['loc'] = v3(a.get_actor_location())
        try:
            out['hidden'] = bool(a.get_editor_property('hidden'))
        except Exception:
            pass
        try:
            out['tags'] = [str(t) for t in a.tags]
        except Exception:
            pass
        c = a.get_component_by_class(comp_cls)
        if c:
            try:
                out['mass_kg'] = round(float(c.get_editor_property('mass_kg')), 4)
            except Exception as e:
                out['mass_err'] = str(e)
            try:
                out['surface_T_K'] = round(float(c.get_editor_property('surface_temperature_k')), 3)
            except Exception:
                pass
            try:
                out['phase_call'] = enum_name(c.get_phase())
            except Exception as e:
                out['phase_err'] = str(e)
            try:
                p = c.get_editor_property('profile')
                pd = {}
                for prop, key in (('material_name', 'material'), ('temperature_k', 'T_K'),
                                  ('phase', 'phase'), ('solid_fraction', 'solid_fraction'),
                                  ('b_is_freezable', 'freezable'), ('melting_point_k', 'melt_K')):
                    try:
                        val = p.get_editor_property(prop)
                        pd[key] = enum_name(val) if prop == 'phase' else (float(val) if isinstance(val, (int, float)) and not isinstance(val, bool) else val)
                    except Exception:
                        try:
                            val = getattr(p, prop)
                            pd[key] = enum_name(val) if prop == 'phase' else (float(val) if isinstance(val, (int, float)) and not isinstance(val, bool) else val)
                        except Exception as e2:
                            pd[key] = 'ERR:' + str(e2)
                if 'material' in pd:
                    pd['material'] = str(pd['material']).split('.')[-1]
                out['profile'] = pd
            except Exception as e:
                out['profile_err'] = str(e)
    except Exception:
        out['error'] = traceback.format_exc()
    return out

report = {'pie': False}
try:
    worlds = u.EditorLevelLibrary.get_pie_worlds(False)
    report['pie_world_count'] = len(worlds)
    if worlds:
        report['pie'] = True
        w = worlds[0]
        report['world'] = w.get_name()
        pc = u.GameplayStatics.get_player_controller(w, 0)
        pawn = pc.get_controlled_pawn() if pc else None
        report['pawn'] = v3(pawn.get_actor_location()) if pawn else None
        if pawn:
            try:
                pc_loc = pawn.get_actor_location()
                report['pawn_rotation'] = v3(pawn.get_actor_rotation().euler())
            except Exception:
                pass
        if pc:
            try:
                loc, rot = pc.get_player_view_point()
                report['view_point_loc'] = v3(loc)
                fwd = u.MathLibrary.get_forward_vector(rot)
                report['view_forward'] = v3(fwd)
            except Exception as e:
                report['view_err'] = str(e)
        director = None
        for a in u.ActorIterator(w):
            if a.get_class().get_name() == 'PlayableLabDirector':
                director = a
                break
        report['director'] = director.get_name() if director else None
        if director:
            try:
                n = int(director.get_objective_count())
                report['objective_count'] = n
                report['objectives_done'] = [bool(director.is_objective_done(i)) for i in range(n)]
            except Exception as e:
                report['objectives_err'] = str(e)
            try:
                report['feedback'] = str(director.get_feedback_text())
            except Exception as e:
                report['feedback_err'] = str(e)
            try:
                report['journal'] = str(director.get_journal_text())
            except Exception as e:
                report['journal_err'] = str(e)
            try:
                report['hint'] = str(director.get_next_hint_text())
            except Exception as e:
                report['hint_err'] = str(e)
            try:
                report['telemetry'] = str(director.get_telemetry_text())
            except Exception as e:
                report['telemetry_err'] = str(e)
            try:
                report['combo'] = str(director.get_combined_experiment_text())
            except Exception as e:
                report['combo_err'] = str(e)
            try:
                report['log_lineage_count'] = int(director.get_log_lineage_count())
            except Exception as e:
                report['log_lineage_err'] = str(e)
            try:
                report['hud_visible'] = bool(director.is_guide_hud_diagnostics_visible())
            except Exception:
                pass
            try:
                report['water'] = state_of(director.get_water_sample(), u.MaterialStateComponent)
            except Exception as e:
                report['water_err'] = str(e)
            try:
                report['copper'] = state_of(director.get_copper_sample(), u.MaterialStateComponent)
            except Exception as e:
                report['copper_err'] = str(e)
            try:
                report['log'] = state_of(director.get_log_sample(), u.MaterialStateComponent)
            except Exception as e:
                report['log_err'] = str(e)
            try:
                pad = director.get_heat_pad()
                report['heat_pad'] = {'name': pad.get_name(),
                                      'heat_j_per_sec': float(pad.get_editor_property('heat_j_per_sec')),
                                      'active': float(pad.get_editor_property('heat_j_per_sec')) > 0.0} if pad else None
            except Exception as e:
                report['heat_pad_err'] = str(e)
        # Actor census for playable-related tags.
        counts = {}
        terra = []
        for a in u.ActorIterator(w):
            try:
                tags = [str(t) for t in a.tags]
                for ts in tags:
                    if ts.startswith('Playable') or ts.startswith('MaterialLabSlice') or ts == 'TerraTarget' or ts == 'SliceKerfChip':
                        counts[ts] = counts.get(ts, 0) + 1
                if 'TerraTarget' in tags or any(t.startswith('ZBID:TT5_Copper') for t in tags):
                    st = state_of(a, u.MaterialStateComponent) or {}
                    st['tags'] = tags
                    terra.append(st)
            except Exception:
                pass
        report['tag_counts'] = counts
        report['terra_targets'] = terra
        try:
            import os
            sg = 'C:/Users/Hasee/Desktop/projekt/Game-Playable/Game/Saved/SaveGames'
            files = {}
            if os.path.isdir(sg):
                for fn in os.listdir(sg):
                    p = os.path.join(sg, fn)
                    files[fn] = os.path.getsize(p)
            report['save_files'] = files
        except Exception as e:
            report['save_files_err'] = str(e)
        try:
            report['hud_widgets'] = [x for x in dir(director) if 'hud' in x.lower()] if director else []
        except Exception:
            pass
except Exception:
    report['error'] = traceback.format_exc()

try:
    with open(OUT, 'w', encoding='utf-8') as f:
        json.dump(report, f, indent=2, ensure_ascii=False)
    print('PLAYABLE_REPORT_OK ' + OUT)
except Exception as e:
    print('PLAYABLE_REPORT_WRITE_FAIL ' + str(e))
print(json.dumps(report, ensure_ascii=False)[:2000])
