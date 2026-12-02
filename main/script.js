document.querySelectorAll('a[href^="#"]').forEach((link) => {
  link.addEventListener('click', (event) => {
    const target = document.querySelector(link.getAttribute('href'));

    if (!target) {
      event.preventDefault();
      return;
    }

    event.preventDefault();
    target.scrollIntoView({ behavior: 'smooth', block: 'start' });
  });
});

document.querySelectorAll('.toggle[role="switch"]').forEach((toggle) => {
  toggle.addEventListener('click', () => {
    const isChecked = toggle.getAttribute('aria-checked') === 'true';
    toggle.setAttribute('aria-checked', String(!isChecked));
    toggle.setAttribute(
      'aria-label',
      `Световой сигнал ${isChecked ? 'выключён' : 'включён'}`
    );
  });
});