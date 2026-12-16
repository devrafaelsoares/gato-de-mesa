/** Seasonal outfits drawn over any coat */
export type Theme = "none" | "christmas";

/** What the user picked: a theme, or let the calendar decide */
export type ThemeChoice = Theme | "auto";

export const THEME_CHOICES: readonly { value: ThemeChoice; name: string }[] = [
  { value: "auto", name: "Automático (Natal em dezembro)" },
  { value: "christmas", name: "Natal" },
  { value: "none", name: "Nenhum" },
];

/** Christmas season: December 1st to January 6th (Dia de Reis) */
export function isChristmasSeason(date: Date): boolean {
  const month = date.getMonth();
  return month === 11 || (month === 0 && date.getDate() <= 6);
}

export function activeTheme(choice: ThemeChoice, date: Date): Theme {
  if (choice !== "auto") return choice;
  return isChristmasSeason(date) ? "christmas" : "none";
}
