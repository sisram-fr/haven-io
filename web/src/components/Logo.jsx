// haven-io : logos dessinés en SVG dans le code (pas de fichier image) : symbole sqidram (marque) et symbole Haven-io (produit).

export function LogoMark({ class: cls = "size-9", id = "lg" }) {
  return (
    <svg class={cls} viewBox="0 0 48 48" fill="none" aria-hidden="true">
      <defs>
        <linearGradient id={id + "a"} x1="14" y1="4" x2="42" y2="26" gradientUnits="userSpaceOnUse">
          <stop stop-color="#38BDF8" />
          <stop offset="1" stop-color="#0084CB" />
        </linearGradient>
        <linearGradient id={id + "b"} x1="6" y1="22" x2="34" y2="44" gradientUnits="userSpaceOnUse">
          <stop stop-color="#818CF8" stop-opacity="0.85" />
          <stop offset="1" stop-color="#0284C7" stop-opacity="0.35" />
        </linearGradient>
      </defs>
      <path d="M14 11C14 7.13401 17.134 4 21 4H35C38.866 4 42 7.13401 42 11C42 19.2843 35.2843 26 27 26H14V11Z" fill={`url(#${id}a)`} />
      <path d="M34 37C34 40.866 30.866 44 27 44H13C9.13401 44 6 40.866 6 37C6 28.7157 12.7157 22 21 22H34V37Z" fill={`url(#${id}b)`} />
      <circle cx="39" cy="39" r="3.5" fill="#38BDF8" />
    </svg>
  );
}

// « sqidram » : s et id en blanc (ou foncé en thème clair), q en bleu ciel, ram plus léger.
export function Wordmark({ class: cls = "text-xl", onDark = false }) {
  const main = onDark ? "text-white" : "text-slate-900 dark:text-white";
  return (
    <span class={`font-extrabold tracking-tighter ${main} ${cls}`}>
      s<span class="text-sky-400">q</span>id<span class="font-semibold text-slate-400">ram</span>
    </span>
  );
}

// Symbole Haven-io (piste 1 retenue) : le symbole sqidram devenu maison.
// La plaque du haut est un toit ; la plaque du bas et le point sont ceux de sqidram.
export function HavenMark({ class: cls = "size-9", id = "hv" }) {
  return (
    <svg class={cls} viewBox="0 0 48 48" fill="none" aria-hidden="true">
      <defs>
        <linearGradient id={id + "a"} x1="6" y1="4" x2="42" y2="26" gradientUnits="userSpaceOnUse">
          <stop stop-color="#38BDF8" />
          <stop offset="1" stop-color="#0084CB" />
        </linearGradient>
        <linearGradient id={id + "b"} x1="6" y1="22" x2="34" y2="44" gradientUnits="userSpaceOnUse">
          <stop stop-color="#818CF8" stop-opacity="0.85" />
          <stop offset="1" stop-color="#0284C7" stop-opacity="0.35" />
        </linearGradient>
      </defs>
      <path d="M21.2 5.3C22.9 4 25.1 4 26.8 5.3L39.6 15C41.1 16.1 42 17.9 42 19.8V26H6V19.8C6 17.9 6.9 16.1 8.4 15Z" fill={`url(#${id}a)`} />
      <path d="M34 37C34 40.9 30.9 44 27 44H13C9.1 44 6 40.9 6 37C6 28.7 12.7 22 21 22H34V37Z" fill={`url(#${id}b)`} />
      <circle cx="39" cy="39" r="3.5" fill="#38BDF8" />
    </svg>
  );
}

// Nom du produit écrit comme « sqidram » : « haven » en gras, « -io » plus léger et gris.
export function ProductName({ class: cls = "text-2xl" }) {
  return (
    <span class={`font-extrabold tracking-tighter text-slate-900 dark:text-white ${cls}`}>
      haven<span class="font-semibold text-slate-400">-io</span>
    </span>
  );
}

export function Brand() {
  return (
    <span class="flex items-center gap-2.5">
      <HavenMark class="size-9" id="hd" />
      <ProductName />
    </span>
  );
}
