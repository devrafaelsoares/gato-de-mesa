import { contextBridge, ipcRenderer } from "electron";
import type { CatInput, CatView, Settings, Skin } from "../domain/types";
import type { PanelAction, PanelModel } from "../ui/panel";

/** What the extension installer shows */
export interface InstallInfo {
  browsers: { id: string; name: string; page: string; firefox: boolean }[];
  folder: string;
  connected: boolean;
}

const api = {
  getView: (): Promise<CatView> => ipcRenderer.invoke("view"),
  onView: (cb: (view: CatView) => void) => ipcRenderer.on("view", (_e, v: CatView) => cb(v)),
  onInput: (cb: (input: CatInput) => void) => ipcRenderer.on("input", (_e, i: CatInput) => cb(i)),
  openMenu: () => ipcRenderer.send("menu"),
  grab: (on: boolean) => ipcRenderer.send("grab", on),
  menuModel: (): Promise<PanelModel> => ipcRenderer.invoke("menu:model"),
  onMenuModel: (cb: (model: PanelModel) => void) => ipcRenderer.on("menu:model", (_e, m: PanelModel) => cb(m)),
  menuUpdate: (patch: Partial<Settings>) => ipcRenderer.send("menu:update", patch),
  menuAction: (name: PanelAction) => ipcRenderer.send("menu:action", name),
  menuResize: (height: number) => ipcRenderer.send("menu:resize", height),
  installInfo: (): Promise<InstallInfo> => ipcRenderer.invoke("install:info"),
  onInstallStatus: (cb: (connected: boolean) => void) => ipcRenderer.on("install:status", (_e, c: boolean) => cb(c)),
  installOpen: (id: string): Promise<boolean> => ipcRenderer.invoke("install:open", id),
  installCopy: (text: string) => ipcRenderer.send("install:copy", text),
  installFolder: () => ipcRenderer.send("install:folder"),
  dragStart: () => ipcRenderer.send("drag:start"),
  dragMove: (dx: number, dy: number) => ipcRenderer.send("drag:move", dx, dy),
  dragEnd: () => ipcRenderer.send("drag:end"),
  saveSkin: (skin: Skin): Promise<void> => ipcRenderer.invoke("skin:save", skin),
};

export type DeskApi = typeof api;

contextBridge.exposeInMainWorld("desk", api);
